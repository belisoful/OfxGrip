// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/gpu/CudaKernelBackend.hpp>

#include <ofxgrip/core/KernelTile.hpp>

#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

namespace {

using cuda::CudaDevicePointer;
using cuda::CudaDriver;
using cuda::CudaObject;
using cuda::CudaResult;
using cuda::kCudaSuccess;

Error failed(const CudaDriver& driver, const char* what, CudaResult result)
{
	const char* name = nullptr;
	driver.getErrorName(result, &name);
	return Error::make(ErrorCode::Render, what).with("cudaResult", std::to_string(result)).with("cudaError", name != nullptr ? name : "unknown");
}

CudaDevicePointer devicePointer(const void* handle) noexcept;

/*! Points a copy at the window of a host's frame. */
void placeInFrame(cuda::CudaMemcpy2D& copy, const GpuImage& frame, const RectI& window) noexcept
{
	copy.destinationXBytes = static_cast<std::size_t>(window.x1 - frame.desc.bounds.x1) * frame.desc.pixelBytes();
	copy.destinationY = static_cast<std::size_t>(window.y1 - frame.desc.bounds.y1);
	copy.destinationType = cuda::kCudaMemoryDevice;
	copy.destinationDevice = devicePointer(frame.handle);
	copy.destinationPitch = static_cast<std::size_t>(frame.rowBytes);
}

/*! Writes RGBA floats of the window into a frame of another depth, and waits for the copy. */
Error storeConverted(const CudaDriver& driver, const std::vector<float>& result, const GpuImage& frame, const RectI& window)
{
	const std::size_t componentBytes = frame.desc.pixelBytes() / 4;
	std::vector<std::uint8_t> stored(result.size() * componentBytes);
	for (std::size_t i = 0; i < result.size(); ++i) {
		writeComponent(stored.data(), frame.desc.depth, i, result[i]);
	}
	cuda::CudaMemcpy2D copy;
	copy.sourceType = cuda::kCudaMemoryHost;
	copy.sourceHost = stored.data();
	copy.widthBytes = static_cast<std::size_t>(window.width()) * frame.desc.pixelBytes();
	copy.sourcePitch = copy.widthBytes;
	copy.height = static_cast<std::size_t>(window.height());
	placeInFrame(copy, frame, window);
	const CudaResult copied = driver.memcpy2DAsync(&copy, frame.queue);
	const CudaResult finished = driver.streamSynchronize(frame.queue);
	if (copied != kCudaSuccess || finished != kCudaSuccess) {
		return failed(driver, "CUDA copied no converted result into the host's frame", copied != kCudaSuccess ? copied : finished);
	}
	return Error::none();
}

CudaDevicePointer devicePointer(const void* handle) noexcept
{
	return static_cast<CudaDevicePointer>(reinterpret_cast<std::uintptr_t>(handle));
}

int formatFor(BitDepth depth) noexcept
{
	switch (depth) {
	case BitDepth::UInt8: return cuda::kCudaFormatUInt8;
	case BitDepth::UInt16: return cuda::kCudaFormatUInt16;
	case BitDepth::Half: return cuda::kCudaFormatHalf;
	case BitDepth::Float: return cuda::kCudaFormatFloat;
	default: return 0;
	}
}

unsigned channelsFor(Components components) noexcept
{
	// A CUDA array holds 1, 2, or 4 channels.
	switch (components) {
	case Components::RGBA: return 4;
	case Components::Alpha: return 1;
	default: return 0;
	}
}

std::uint64_t fnv1a(std::string_view bytes) noexcept
{
	std::uint64_t hash = 1469598103934665603ull;
	for (const char c : bytes) {
		hash ^= static_cast<std::uint8_t>(c);
		hash *= 1099511628211ull;
	}
	return hash;
}

std::size_t alignUp(std::size_t value, std::size_t alignment) noexcept
{
	return (value + alignment - 1) / alignment * alignment;
}

/*! One loaded module. The launch mutex serializes the launches that share its constant memory. */
struct Module {
	void* context{nullptr};
	void* module{nullptr};
	void* function{nullptr};
	CudaDevicePointer globals{0};
	std::size_t globalsBytes{0};
	int textureAlignment{0};
	int pitchAlignment{0};
	std::mutex launch;
};

/*! Everything one dispatch creates on the device, released on every path out. */
struct Frame {
	const CudaDriver& driver;
	std::vector<CudaDevicePointer> memory;
	std::vector<void*> arrays;
	std::vector<CudaObject> textures;
	std::vector<CudaObject> surfaces;

	explicit Frame(const CudaDriver& d) : driver(d) {}
	Frame(const Frame&) = delete;
	Frame& operator=(const Frame&) = delete;
	~Frame()
	{
		for (CudaObject object : textures) {
			driver.texObjectDestroy(object);
		}
		for (CudaObject object : surfaces) {
			driver.surfObjectDestroy(object);
		}
		for (void* array : arrays) {
			driver.arrayDestroy(array);
		}
		for (CudaDevicePointer pointer : memory) {
			driver.memFree(pointer);
		}
	}

	Error array(std::size_t width, std::size_t height, int format, unsigned channels, void*& out)
	{
		cuda::CudaArrayDescriptor descriptor;
		descriptor.width = width;
		descriptor.height = height;
		descriptor.format = format;
		descriptor.channels = channels;
		if (CudaResult r = driver.arrayCreate(&out, &descriptor); r != kCudaSuccess) {
			out = nullptr;
			return failed(driver, "CUDA created no array", r);
		}
		arrays.push_back(out);
		return Error::none();
	}

	Error texture(const cuda::CudaResourceDescriptor& resource, CudaObject& out)
	{
		cuda::CudaTextureDescriptor descriptor;
		descriptor.addressMode[0] = cuda::kCudaAddressClamp;
		descriptor.addressMode[1] = cuda::kCudaAddressClamp;
		descriptor.addressMode[2] = cuda::kCudaAddressClamp;
		descriptor.filterMode = cuda::kCudaFilterLinear;
		descriptor.flags = cuda::kCudaNormalizedCoordinates;
		if (CudaResult r = driver.texObjectCreate(&out, &resource, &descriptor, nullptr); r != kCudaSuccess) {
			return failed(driver, "CUDA created no texture object", r);
		}
		textures.push_back(out);
		return Error::none();
	}
};

}  // namespace

int cudaToolkitVersionOf(std::string_view ptx) noexcept
{
	constexpr std::string_view kMarker = "Cuda compilation tools, release ";
	// The line sits in the comment block that opens the module, before any directive.
	const std::size_t marker = ptx.substr(0, 1024).find(kMarker);
	if (marker == std::string_view::npos) {
		return 0;
	}
	std::size_t at = marker + kMarker.size();
	const auto number = [&ptx, &at](int& out) {
		const std::size_t start = at;
		long value = 0;
		while (at < ptx.size() && ptx[at] >= '0' && ptx[at] <= '9' && value < 100000) {
			value = value * 10 + (ptx[at] - '0');
			++at;
		}
		out = static_cast<int>(value);
		return at > start && value < 100000;
	};
	int major = 0;
	int minor = 0;
	if (!number(major) || at >= ptx.size() || ptx[at] != '.') {
		return 0;
	}
	++at;
	if (!number(minor)) {
		return 0;
	}
	return major * 1000 + minor * 10;
}

struct CudaKernelBackend::Impl {
	const CudaDriver* driver{nullptr};
	mutable std::mutex mutex;
	std::map<std::string, std::unique_ptr<Module>> modules;

	Error moduleFor(void* context, const KernelDispatch& d, Module*& out);
	Error sourceTexture(Frame& frame, const Module& module, const GpuImage& image, void* stream, CudaObject& out);
};

CudaKernelBackend::CudaKernelBackend() : CudaKernelBackend(CudaDriver::system()) {}

CudaKernelBackend::CudaKernelBackend(const CudaDriver* driver) : impl_(std::make_unique<Impl>())
{
	impl_->driver = driver != nullptr && driver->complete() ? driver : nullptr;
}

CudaKernelBackend::~CudaKernelBackend()
{
	releaseDeviceState();
}

void CudaKernelBackend::releaseDeviceState()
{
	if (impl_->driver == nullptr) {
		return;
	}
	std::lock_guard<std::mutex> lock(impl_->mutex);
	// A module unloads only inside its own context; a context that is gone took its modules.
	void* current = nullptr;
	impl_->driver->ctxGetCurrent(&current);
	for (auto& [key, module] : impl_->modules) {
		if (module->module != nullptr && module->context == current) {
			impl_->driver->moduleUnload(module->module);
		}
	}
	impl_->modules.clear();
}

bool CudaKernelBackend::available() const noexcept
{
	return impl_->driver != nullptr;
}

bool CudaKernelBackend::accepts(const KernelImplementation& implementation) const noexcept
{
	if (impl_->driver == nullptr) {
		return false;
	}
	const int toolkit = cudaToolkitVersionOf(implementation.source);
	const int driver = impl_->driver->version();
	return toolkit == 0 || driver == 0 || driver >= toolkit;
}

std::size_t CudaKernelBackend::cachedModuleCount() const
{
	std::lock_guard<std::mutex> lock(impl_->mutex);
	return impl_->modules.size();
}

void CudaKernelBackend::registerWithEngine()
{
	static std::once_flag once;
	std::call_once(once, []() { KernelEngine::shared().registerBackend(std::make_unique<CudaKernelBackend>()); });
}

Error CudaKernelBackend::Impl::moduleFor(void* context, const KernelDispatch& d, Module*& out)
{
	const std::string& ptx = d.implementation->source;
	const std::string key = std::to_string(reinterpret_cast<std::uintptr_t>(context)) + "|" + d.cacheKey + "|" + std::to_string(fnv1a(ptx)) + "|" + std::to_string(ptx.size());
	std::lock_guard<std::mutex> lock(mutex);
	if (auto it = modules.find(key); it != modules.end()) {
		out = it->second.get();
		return Error::none();
	}
	auto loaded = std::make_unique<Module>();
	loaded->context = context;
	// The image is PTX text; std::string keeps the terminator the driver reads to.
	if (CudaResult r = driver->moduleLoadData(&loaded->module, ptx.c_str()); r != kCudaSuccess) {
		return failed(*driver, "CUDA loaded no module from the kernel's PTX", r).with("kernel", d.cacheKey);
	}
	const std::string& entry = d.layout->entryPoint();
	if (CudaResult r = driver->moduleGetFunction(&loaded->function, loaded->module, entry.c_str()); r != kCudaSuccess) {
		driver->moduleUnload(loaded->module);
		return failed(*driver, "The CUDA module has no such kernel function", r).with("entryPoint", entry);
	}
	if (CudaResult r = driver->moduleGetGlobal(&loaded->globals, &loaded->globalsBytes, loaded->module, kCudaGlobalsName); r != kCudaSuccess) {
		driver->moduleUnload(loaded->module);
		return failed(*driver, "The CUDA module has no globals block", r).with("global", kCudaGlobalsName);
	}
	if (loaded->globalsBytes < d.layout->globalsLength()) {
		driver->moduleUnload(loaded->module);
		return Error::make(ErrorCode::InvalidParameter, "The CUDA module's globals block is smaller than its reflection layout; rebuild the PTX with the layout")
		    .with("module", std::to_string(loaded->globalsBytes))
		    .with("layout", std::to_string(d.layout->globalsLength()));
	}
	int device = 0;
	if (driver->ctxGetDevice(&device) == kCudaSuccess) {
		driver->deviceGetAttribute(&loaded->textureAlignment, cuda::kCudaAttributeTextureAlignment, device);
		driver->deviceGetAttribute(&loaded->pitchAlignment, cuda::kCudaAttributeTexturePitchAlignment, device);
	}
	out = loaded.get();
	modules.emplace(key, std::move(loaded));
	return Error::none();
}

Error CudaKernelBackend::Impl::sourceTexture(Frame& frame, const Module& module, const GpuImage& image, void* stream, CudaObject& out)
{
	const int format = formatFor(image.desc.depth);
	const unsigned channels = channelsFor(image.desc.components);
	if (format == 0 || channels == 0 || image.rowBytes <= 0) {
		return Error::make(ErrorCode::Format, "CUDA has no texture format for this frame layout").with("components", std::string(toString(image.desc.components)));
	}
	const std::size_t width = static_cast<std::size_t>(image.desc.bounds.width());
	const std::size_t height = static_cast<std::size_t>(image.desc.bounds.height());
	const std::size_t pitch = static_cast<std::size_t>(image.rowBytes);
	const CudaDevicePointer pointer = devicePointer(image.handle);
	cuda::CudaResourceDescriptor resource;
	// In place when the host's memory meets the device's texture alignment (and the host allows
	// reading it in place: Q-RESOLVE-031); through an array otherwise.
	const bool aligned = module.textureAlignment > 0 && module.pitchAlignment > 0 && pointer % static_cast<CudaDevicePointer>(module.textureAlignment) == 0
	                     && pitch % static_cast<std::size_t>(module.pitchAlignment) == 0;
	if (aligned && !image.needsIntermediateCopy) {
		resource.type = cuda::kCudaResourcePitch2D;
		resource.resource.pitch2D.pointer = pointer;
		resource.resource.pitch2D.format = format;
		resource.resource.pitch2D.channels = channels;
		resource.resource.pitch2D.width = width;
		resource.resource.pitch2D.height = height;
		resource.resource.pitch2D.pitchBytes = pitch;
		return frame.texture(resource, out);
	}
	void* array = nullptr;
	if (Error e = frame.array(width, height, format, channels, array)) {
		return e;
	}
	cuda::CudaMemcpy2D copy;
	copy.sourceType = cuda::kCudaMemoryDevice;
	copy.sourceDevice = pointer;
	copy.sourcePitch = pitch;
	copy.destinationType = cuda::kCudaMemoryArray;
	copy.destinationArray = array;
	copy.widthBytes = width * image.desc.pixelBytes();
	copy.height = height;
	if (CudaResult r = driver->memcpy2DAsync(&copy, stream); r != kCudaSuccess) {
		return failed(*driver, "CUDA copied no source frame into an array", r);
	}
	resource.type = cuda::kCudaResourceArray;
	resource.resource.array.array = array;
	return frame.texture(resource, out);
}

Error CudaKernelBackend::makeScratch(const KernelImage& like, const RectI& bounds, KernelImage& out)
{
	if (impl_->driver == nullptr) {
		return Error::make(ErrorCode::MissingHostFeature, "No CUDA driver is loaded");
	}
	if (!like.isGpu() || like.gpu.api != GpuApi::Cuda || bounds.empty()) {
		return Error::make(ErrorCode::InvalidParameter, "A CUDA scratch image needs a CUDA frame and bounds");
	}
	const CudaDriver* driver = impl_->driver;
	const std::size_t rowBytes = static_cast<std::size_t>(bounds.width()) * 4 * sizeof(float);
	CudaDevicePointer pointer = 0;
	if (CudaResult r = driver->memAlloc(&pointer, rowBytes * static_cast<std::size_t>(bounds.height())); r != kCudaSuccess) {
		return Error::make(ErrorCode::Memory, "CUDA allocated no memory for a scratch image").with("cudaResult", std::to_string(r));
	}
	out = KernelImage{};
	out.connected = true;
	out.gpu.api = GpuApi::Cuda;
	out.gpu.device = like.gpu.device;
	out.gpu.queue = like.gpu.queue;
	out.gpu.handle = reinterpret_cast<void*>(static_cast<std::uintptr_t>(pointer));
	out.gpu.desc = like.gpu.desc;
	out.gpu.desc.bounds = bounds;
	out.gpu.desc.regionOfDefinition = bounds;
	out.gpu.desc.depth = BitDepth::Float;
	out.gpu.desc.components = Components::RGBA;
	out.gpu.rowBytes = static_cast<std::ptrdiff_t>(rowBytes);
	out.owner = std::shared_ptr<void>(new CudaDevicePointer(pointer), [driver](void* held) {
		auto* memory = static_cast<CudaDevicePointer*>(held);
		driver->memFree(*memory);
		delete memory;
	});
	return Error::none();
}

Error CudaKernelBackend::uploadImage(const KernelImage& like, const ImageView& pixels, KernelImage& out)
{
	if (!pixels.valid() || pixels.desc.depth != BitDepth::Float || pixels.desc.components != Components::RGBA) {
		return Error::make(ErrorCode::InvalidParameter, "A CUDA upload needs a 32-bit float RGBA image");
	}
	if (Error e = makeScratch(like, pixels.desc.bounds, out)) {
		return e;
	}
	const CudaDriver& driver = *impl_->driver;
	const RectI& bounds = pixels.desc.bounds;
	const auto devicePointer = static_cast<CudaDevicePointer>(reinterpret_cast<std::uintptr_t>(out.gpu.handle));
	cuda::CudaMemcpy2D copy;
	copy.sourceType = cuda::kCudaMemoryHost;
	copy.destinationType = cuda::kCudaMemoryDevice;
	copy.destinationDevice = devicePointer;
	copy.destinationPitch = static_cast<std::size_t>(out.gpu.rowBytes);
	copy.widthBytes = pixels.desc.minimumRowBytes();
	// A top-down view has a negative stride, which CUDA_MEMCPY2D cannot state: copy it a row at a time.
	const bool bottomUp = pixels.rowBytes > 0;
	copy.height = bottomUp ? static_cast<std::size_t>(bounds.height()) : 1;
	copy.sourcePitch = bottomUp ? static_cast<std::size_t>(pixels.rowBytes) : copy.widthBytes;
	for (int y = bounds.y1; y < (bottomUp ? bounds.y1 + 1 : bounds.y2); ++y) {
		copy.sourceHost = pixels.pixel(bounds.x1, y);
		copy.destinationY = static_cast<std::size_t>(y - bounds.y1);
		if (CudaResult r = driver.memcpy2DAsync(&copy, like.gpu.queue); r != kCudaSuccess) {
			out = KernelImage{};
			return failed(driver, "CUDA copied no image to the device", r);
		}
	}
	out.gpu.desc.premultiplication = pixels.desc.premultiplication;
	return Error::none();
}

Error CudaKernelBackend::dispatch(const KernelDispatch& d)
{
	if (impl_->driver == nullptr) {
		return Error::make(ErrorCode::MissingHostFeature, "No CUDA driver is loaded");
	}
	const CudaDriver& driver = *impl_->driver;
	const KernelLayout& layout = *d.layout;
	if (layout.form() != KernelBindingForm::Block) {
		return Error::make(ErrorCode::InvalidParameter, "The CUDA backend needs the CUDA target's block layout");
	}
	const GpuImage& out = d.destination.gpu;
	if (out.api != GpuApi::Cuda || out.handle == nullptr || out.rowBytes <= 0) {
		return Error::make(ErrorCode::InvalidParameter, "The CUDA backend writes a CUDA frame");
	}
	if (formatFor(out.desc.depth) == 0 || out.desc.components != Components::RGBA) {
		return Error::make(ErrorCode::Format, "The CUDA backend writes RGBA frames").with("depth", std::string(toString(out.desc.depth))).with("components", std::string(toString(out.desc.components)));
	}
	const RectI window = d.window.empty() ? out.desc.bounds : d.window.intersect(out.desc.bounds);
	if (window.empty()) {
		return Error::none();
	}
	void* context = nullptr;
	if (CudaResult r = driver.ctxGetCurrent(&context); r != kCudaSuccess || context == nullptr) {
		return Error::make(ErrorCode::MissingHostFeature, "The host made no CUDA context current on the render thread");
	}
	if (d.abort && d.abort()) {
		return Error::cancelled();
	}
	Module* module = nullptr;
	if (Error e = impl_->moduleFor(context, d, module)) {
		return e;
	}
	void* stream = out.queue;
	Frame frame(driver);

	// The uniforms and the tile, in one device allocation.
	const std::size_t uniformsBytes = std::max<std::size_t>(layout.uniformsLength(), 16);
	const std::size_t tileOffset = alignUp(uniformsBytes, 16);
	CudaDevicePointer block = 0;
	if (CudaResult r = driver.memAlloc(&block, tileOffset + sizeof(GripTile)); r != kCudaSuccess) {
		return Error::make(ErrorCode::Memory, "CUDA allocated no memory for the kernel's uniforms").with("cudaResult", std::to_string(r));
	}
	frame.memory.push_back(block);

	Bytes globals(std::max<std::size_t>(layout.globalsLength(), 1), 0);
	auto put = [&globals](std::size_t offset, const void* data, std::size_t size) {
		if (offset + size <= globals.size()) {
			std::memcpy(globals.data() + offset, data, size);
		}
	};
	std::vector<std::optional<RectI>> bounds(layout.textureCount());
	for (const KernelBindingPlan::Texture& bound : d.plan->textures) {
		const KernelTexture* texture = layout.textureNamed(bound.name);
		const KernelImage* image = kernelImageFor(d, bound);
		CudaObject object = 0;
		if (image != nullptr && image->connected && image->isGpu() && image->gpu.handle != nullptr) {
			if (image->gpu.api != GpuApi::Cuda) {
				return Error::make(ErrorCode::InvalidParameter, "The CUDA backend reads CUDA sources").with("texture", bound.name);
			}
			if (Error e = impl_->sourceTexture(frame, *module, image->gpu, stream, object)) {
				return e.with("texture", bound.name);
			}
			if (bound.mapIndex < bounds.size()) {
				bounds[bound.mapIndex] = image->gpu.desc.bounds;
			}
		} else {
			if (image != nullptr && image->connected && !image->isGpu()) {
				return Error::make(ErrorCode::InvalidParameter, "The CUDA backend reads CUDA sources").with("texture", bound.name);
			}
			// A disconnected image reads transparent black: one zero texel.
			void* array = nullptr;
			if (Error e = frame.array(1, 1, cuda::kCudaFormatFloat, 4, array)) {
				return e;
			}
			const float zero[4] = {0, 0, 0, 0};
			cuda::CudaMemcpy2D clear;
			clear.sourceType = cuda::kCudaMemoryHost;
			clear.sourceHost = zero;
			clear.sourcePitch = sizeof zero;
			clear.destinationType = cuda::kCudaMemoryArray;
			clear.destinationArray = array;
			clear.widthBytes = sizeof zero;
			clear.height = 1;
			if (CudaResult r = driver.memcpy2D(&clear); r != kCudaSuccess) {
				return failed(driver, "CUDA cleared no empty texture", r);
			}
			cuda::CudaResourceDescriptor resource;
			resource.type = cuda::kCudaResourceArray;
			resource.resource.array.array = array;
			if (Error e = frame.texture(resource, object)) {
				return e;
			}
		}
		put(texture->blockOffset, &object, sizeof object);
	}

	// The destination: a float RGBA array the kernel writes as a surface.
	const KernelTexture& destination = layout.destination();
	if (destination.mapIndex < bounds.size()) {
		bounds[destination.mapIndex] = window;
	}
	const std::size_t width = static_cast<std::size_t>(window.width());
	const std::size_t height = static_cast<std::size_t>(window.height());
	void* staging = nullptr;
	if (Error e = frame.array(width, height, cuda::kCudaFormatFloat, 4, staging)) {
		return e;
	}
	cuda::CudaResourceDescriptor surfaceResource;
	surfaceResource.type = cuda::kCudaResourceArray;
	surfaceResource.resource.array.array = staging;
	CudaObject surface = 0;
	if (CudaResult r = driver.surfObjectCreate(&surface, &surfaceResource); r != kCudaSuccess) {
		return failed(driver, "CUDA created no surface object", r);
	}
	frame.surfaces.push_back(surface);
	put(destination.blockOffset, &surface, sizeof surface);

	// OpenFX frames are bottom-up, so row 0 of every texture is the bottom row.
	const GripTile tile = makeKernelTile(d, window, bounds);
	Bytes uniforms = d.uniforms;
	uniforms.resize(uniformsBytes, 0);
	// The copies go on the kernel's stream, so the kernel starts after them. A copy on the default stream
	// has no order with a stream the host made non-blocking. A refusal waits for the copies before it,
	// because they read this function's memory and write what the frame frees.
	const auto refused = [&](const char* message, CudaResult r) {
		driver.streamSynchronize(stream);
		return failed(driver, message, r);
	};
	if (CudaResult r = driver.memcpyHtoDAsync(block, uniforms.data(), uniformsBytes, stream); r != kCudaSuccess) {
		return refused("CUDA copied no uniforms to the device", r);
	}
	if (CudaResult r = driver.memcpyHtoDAsync(block + tileOffset, &tile, sizeof tile, stream); r != kCudaSuccess) {
		return refused("CUDA copied no tile to the device", r);
	}
	const CudaDevicePointer uniformsPointer = block;
	const CudaDevicePointer tilePointer = block + tileOffset;
	if (layout.hasUniforms()) {
		put(layout.uniformsOffset(), &uniformsPointer, sizeof uniformsPointer);
	}
	if (layout.hasTile()) {
		put(layout.tileOffset(), &tilePointer, sizeof tilePointer);
	}
	for (const KernelConstantValue& constant : d.constants) {
		put(constant.blockOffset, constant.bytes.data(), constant.length);
	}

	const std::array<unsigned, 3>& group = layout.threadGroupSize();
	const unsigned gridX = (static_cast<unsigned>(width) + group[0] - 1) / group[0];
	const unsigned gridY = (static_cast<unsigned>(height) + group[1] - 1) / group[1];
	cuda::CudaMemcpy2D store;
	store.sourceType = cuda::kCudaMemoryArray;
	store.sourceArray = staging;
	store.widthBytes = width * 4 * sizeof(float);
	store.height = height;
	// A frame of another depth takes the result through host memory, where the depth changes.
	const bool converts = out.desc.depth != BitDepth::Float;
	std::vector<float> result(converts ? width * height * 4 : 0);
	if (converts) {
		store.destinationType = cuda::kCudaMemoryHost;
		store.destinationHost = result.data();
		store.destinationPitch = store.widthBytes;
	} else {
		placeInFrame(store, out, window);
	}
	{
		// The module's constant memory is shared by every launch, so the globals stay in place
		// until this launch has finished.
		std::lock_guard<std::mutex> lock(module->launch);
		if (CudaResult r = driver.memcpyHtoDAsync(module->globals, globals.data(), layout.globalsLength(), stream); r != kCudaSuccess) {
			return refused("CUDA copied no globals into the module", r);
		}
		if (CudaResult r = driver.launchKernel(module->function, gridX, gridY, 1, group[0], group[1], group[2], 0, stream, nullptr, nullptr); r != kCudaSuccess) {
			return refused("CUDA launched no kernel", r).with("kernel", d.cacheKey);
		}
		// The one wait covers the store too. OpenFX asks a render without a stream to finish its own
		// work, and a store on the default stream outlives the call. A refused store waits as well,
		// because the kernel still writes the array that this dispatch frees.
		const CudaResult stored = driver.memcpy2DAsync(&store, stream);
		const CudaResult finished = driver.streamSynchronize(stream);
		if (stored != kCudaSuccess) {
			return failed(driver, "CUDA copied no result into the host's frame", stored);
		}
		if (finished != kCudaSuccess) {
			return failed(driver, "The CUDA kernel did not finish", finished).with("kernel", d.cacheKey);
		}
	}
	return converts ? storeConverted(driver, result, out, window) : Error::none();
}

OFXGRIP_NAMESPACE_END
