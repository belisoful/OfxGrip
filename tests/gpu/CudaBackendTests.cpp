// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The CUDA kernel backend and watermark against a fake driver. The fake keeps device memory,
// arrays, and texture and surface objects on the host, so the tests read what the backend
// bound, launched, and stored. A launch runs a hook in place of the kernel. No test here needs
// an NVIDIA GPU, and none proves the pixels a real kernel writes.
#include <ofxgrip/gpu/CudaDriver.hpp>
#include <ofxgrip/gpu/CudaHostWork.hpp>
#include <ofxgrip/gpu/CudaKernelBackend.hpp>
#include <ofxgrip/gpu/CudaLiveImage.hpp>
#include <ofxgrip/gpu/CudaWatermark.hpp>
#include <ofxgrip/gpu/KernelCpu.hpp>
#include <ofxgrip/core/KernelMetadata.hpp>
#include <ofxgrip/core/KernelTile.hpp>

#include <gtest/gtest.h>

#include <cstdlib>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <vector>

OFXGRIP_DECLARE_KERNEL(GripInspect);

using namespace ofxgrip;
using namespace ofxgrip::cuda;

namespace {

struct FakeArray {
	std::size_t width{0};
	std::size_t height{0};
	int format{0};
	unsigned channels{0};
	std::vector<std::uint8_t> bytes;
	std::size_t texelBytes() const { return (format == kCudaFormatFloat ? 4u : format == kCudaFormatUInt8 ? 1u : 2u) * channels; }
	std::size_t rowBytes() const { return width * texelBytes(); }
};

struct FakeObject {
	bool surface{false};
	CudaResourceDescriptor resource;
	CudaTextureDescriptor texture;
};

/*! A copy into device memory whose bytes the driver has read and not yet written. */
struct PendingCopy {
	void* stream{nullptr};
	CudaMemcpy2D copy;
	std::vector<std::uint8_t> rows;
};

/*! The fake driver's state. One at a time; the driver functions are plain function pointers. */
struct Fake {
	void* current{reinterpret_cast<void*>(std::uintptr_t{0x1000})};
	std::set<void*> memory;
	std::map<void*, std::unique_ptr<FakeArray>> arrays;
	std::map<CudaObject, FakeObject> objects;
	CudaObject nextObject{100};
	std::vector<std::uint8_t> globals = std::vector<std::uint8_t>(128, 0);
	std::string function{"fxGripKernel"};
	std::vector<std::string> images;
	int unloads{0};
	int launches{0};
	/*! The stream of each asynchronous copy from host memory. */
	std::vector<void*> copyStreams;
	int synchronizations{0};
	int contextWaits{0};
	std::vector<PendingCopy> pending;
	unsigned grid[3]{0, 0, 0};
	unsigned block[3]{0, 0, 0};
	void* stream{nullptr};
	int textureAlignment{32};
	int pitchAlignment{32};
	std::string failOn;
	int failAfter{0};  // the call of that name that fails, counted from 0
	std::map<std::string, int> calls;
	std::function<void(Fake&)> onLaunch;

	bool fails(const char* name)
	{
		const int call = calls[name]++;
		return failOn == name && call >= failAfter;
	}
	std::size_t liveResources() const { return memory.size() + arrays.size() + objects.size(); }
	FakeArray* arrayOf(CudaObject object)
	{
		auto it = objects.find(object);
		if (it == objects.end() || it->second.resource.type != kCudaResourceArray) {
			return nullptr;
		}
		auto found = arrays.find(it->second.resource.resource.array.array);
		return found == arrays.end() ? nullptr : found->second.get();
	}
};

Fake* gFake = nullptr;
constexpr CudaResult kFailure = 2;

std::uint8_t* hostOf(CudaDevicePointer pointer)
{
	return reinterpret_cast<std::uint8_t*>(static_cast<std::uintptr_t>(pointer));
}

const std::uint8_t* rowOf(int type, const void* host, CudaDevicePointer device, void* array, std::size_t pitch, std::size_t xBytes, std::size_t y)
{
	if (type == kCudaMemoryHost) {
		return static_cast<const std::uint8_t*>(host) + y * pitch + xBytes;
	}
	if (type == kCudaMemoryDevice) {
		return hostOf(device) + y * pitch + xBytes;
	}
	FakeArray* a = gFake->arrays.at(array).get();
	return a->bytes.data() + y * a->rowBytes() + xBytes;
}

/*! Writes the copies that wait on a stream, or on every stream. */
void land(void* stream, bool every = false)
{
	std::vector<PendingCopy> left;
	for (PendingCopy& p : gFake->pending) {
		if (!every && p.stream != stream) {
			left.push_back(std::move(p));
			continue;
		}
		const CudaMemcpy2D& c = p.copy;
		for (std::size_t row = 0; row < c.height; ++row) {
			auto* to = const_cast<std::uint8_t*>(rowOf(c.destinationType, c.destinationHost, c.destinationDevice, c.destinationArray, c.destinationPitch, c.destinationXBytes, c.destinationY + row));
			std::memcpy(to, p.rows.data() + row * c.widthBytes, c.widthBytes);
		}
	}
	gFake->pending = std::move(left);
}

/*! A copy into device memory waits for its stream, as on a card. It is late even where the driver
    promises an order, so a test sees what a render left unfinished. */
CudaResult copy2D(const CudaMemcpy2D* c, void* stream)
{
	land(stream);
	PendingCopy p{stream, *c, std::vector<std::uint8_t>(c->widthBytes * c->height)};
	for (std::size_t row = 0; row < c->height; ++row) {
		std::memcpy(p.rows.data() + row * c->widthBytes, rowOf(c->sourceType, c->sourceHost, c->sourceDevice, c->sourceArray, c->sourcePitch, c->sourceXBytes, c->sourceY + row), c->widthBytes);
	}
	gFake->pending.push_back(std::move(p));
	if (c->destinationType != kCudaMemoryDevice) {
		land(stream);
	}
	return kCudaSuccess;
}

CudaDriver fakeDriver()
{
	CudaDriver d;
	d.init = [](unsigned) -> CudaResult { return kCudaSuccess; };
	d.ctxGetCurrent = [](void** context) -> CudaResult {
		*context = gFake->current;
		return gFake->fails("ctxGetCurrent") ? kFailure : kCudaSuccess;
	};
	d.ctxGetDevice = [](int* device) -> CudaResult {
		*device = 0;
		return kCudaSuccess;
	};
	d.ctxSynchronize = []() -> CudaResult {
		if (gFake->fails("ctxSynchronize")) {
			return kFailure;
		}
		++gFake->contextWaits;
		land(nullptr, true);
		return kCudaSuccess;
	};
	d.deviceGetAttribute = [](int* value, int attribute, int) -> CudaResult {
		*value = attribute == kCudaAttributeTexturePitchAlignment ? gFake->pitchAlignment : gFake->textureAlignment;
		return kCudaSuccess;
	};
	d.getErrorName = [](CudaResult error, const char** name) -> CudaResult {
		*name = error == kFailure ? "CUDA_ERROR_OUT_OF_MEMORY" : nullptr;
		return kCudaSuccess;
	};
	d.moduleLoadData = [](void** module, const void* image) -> CudaResult {
		if (gFake->fails("moduleLoadData")) {
			return kFailure;
		}
		gFake->images.emplace_back(static_cast<const char*>(image));
		*module = reinterpret_cast<void*>(std::uintptr_t{0x2000} + gFake->images.size());
		return kCudaSuccess;
	};
	d.moduleUnload = [](void*) -> CudaResult {
		++gFake->unloads;
		return kCudaSuccess;
	};
	d.moduleGetFunction = [](void** function, void*, const char* name) -> CudaResult {
		if (gFake->fails("moduleGetFunction") || gFake->function != name) {
			return kFailure;
		}
		*function = reinterpret_cast<void*>(std::uintptr_t{0x3000});
		return kCudaSuccess;
	};
	d.moduleGetGlobal = [](CudaDevicePointer* pointer, std::size_t* bytes, void*, const char* name) -> CudaResult {
		if (gFake->fails("moduleGetGlobal") || std::string(name) != kCudaGlobalsName) {
			return kFailure;
		}
		*pointer = static_cast<CudaDevicePointer>(reinterpret_cast<std::uintptr_t>(gFake->globals.data()));
		*bytes = gFake->globals.size();
		return kCudaSuccess;
	};
	d.memAlloc = [](CudaDevicePointer* pointer, std::size_t bytes) -> CudaResult {
		if (gFake->fails("memAlloc")) {
			return kFailure;
		}
		void* block = std::calloc(1, bytes);
		gFake->memory.insert(block);
		*pointer = static_cast<CudaDevicePointer>(reinterpret_cast<std::uintptr_t>(block));
		return kCudaSuccess;
	};
	d.memFree = [](CudaDevicePointer pointer) -> CudaResult {
		void* block = hostOf(pointer);
		gFake->memory.erase(block);
		std::free(block);
		return kCudaSuccess;
	};
	d.memcpyHtoD = [](CudaDevicePointer destination, const void* source, std::size_t bytes) -> CudaResult {
		if (gFake->fails("memcpyHtoD")) {
			return kFailure;
		}
		std::memcpy(hostOf(destination), source, bytes);
		return kCudaSuccess;
	};
	d.memcpyHtoDAsync = [](CudaDevicePointer destination, const void* source, std::size_t bytes, void* stream) -> CudaResult {
		if (gFake->fails("memcpyHtoDAsync")) {
			return kFailure;
		}
		gFake->copyStreams.push_back(stream);
		std::memcpy(hostOf(destination), source, bytes);
		return kCudaSuccess;
	};
	d.memcpy2D = [](const CudaMemcpy2D* copy) -> CudaResult { return gFake->fails("memcpy2D") ? kFailure : copy2D(copy, nullptr); };
	d.memcpy2DAsync = [](const CudaMemcpy2D* copy, void* stream) -> CudaResult { return gFake->fails("memcpy2DAsync") ? kFailure : copy2D(copy, stream); };
	d.arrayCreate = [](void** array, const CudaArrayDescriptor* descriptor) -> CudaResult {
		if (gFake->fails("arrayCreate")) {
			return kFailure;
		}
		auto created = std::make_unique<FakeArray>();
		created->width = descriptor->width;
		created->height = descriptor->height;
		created->format = descriptor->format;
		created->channels = descriptor->channels;
		created->bytes.assign(created->rowBytes() * created->height, 0xcd);
		*array = created.get();
		gFake->arrays[created.get()] = std::move(created);
		return kCudaSuccess;
	};
	d.arrayDestroy = [](void* array) -> CudaResult {
		gFake->arrays.erase(array);
		return kCudaSuccess;
	};
	d.texObjectCreate = [](CudaObject* object, const CudaResourceDescriptor* resource, const CudaTextureDescriptor* texture, const void*) -> CudaResult {
		if (gFake->fails("texObjectCreate")) {
			return kFailure;
		}
		*object = gFake->nextObject++;
		gFake->objects[*object] = FakeObject{false, *resource, *texture};
		return kCudaSuccess;
	};
	d.texObjectDestroy = [](CudaObject object) -> CudaResult {
		gFake->objects.erase(object);
		return kCudaSuccess;
	};
	d.surfObjectCreate = [](CudaObject* object, const CudaResourceDescriptor* resource) -> CudaResult {
		if (gFake->fails("surfObjectCreate")) {
			return kFailure;
		}
		*object = gFake->nextObject++;
		gFake->objects[*object] = FakeObject{true, *resource, CudaTextureDescriptor{}};
		return kCudaSuccess;
	};
	d.surfObjectDestroy = [](CudaObject object) -> CudaResult {
		gFake->objects.erase(object);
		return kCudaSuccess;
	};
	d.launchKernel = [](void*, unsigned gx, unsigned gy, unsigned gz, unsigned bx, unsigned by, unsigned bz, unsigned, void* stream, void**, void**) -> CudaResult {
		if (gFake->fails("launchKernel")) {
			return kFailure;
		}
		land(stream);
		++gFake->launches;
		gFake->grid[0] = gx;
		gFake->grid[1] = gy;
		gFake->grid[2] = gz;
		gFake->block[0] = bx;
		gFake->block[1] = by;
		gFake->block[2] = bz;
		gFake->stream = stream;
		if (gFake->onLaunch) {
			gFake->onLaunch(*gFake);
		}
		return kCudaSuccess;
	};
	d.streamSynchronize = [](void* stream) -> CudaResult {
		if (gFake->fails("streamSynchronize")) {
			return kFailure;
		}
		++gFake->synchronizations;
		land(stream);
		return kCudaSuccess;
	};
	return d;
}

/*! A CUDA frame whose device memory is host memory, with a chosen pitch and alignment. */
struct DeviceFrame {
	ImageDesc desc;
	std::size_t pitch{0};
	void* block{nullptr};
	std::uint8_t* data{nullptr};

	DeviceFrame(const RectI& bounds, BitDepth depth, Components components, std::size_t padding = 0, std::size_t misalign = 0)
	{
		desc.bounds = bounds;
		desc.regionOfDefinition = bounds;
		desc.depth = depth;
		desc.components = components;
		pitch = desc.minimumRowBytes() + padding;
		const std::size_t bytes = pitch * static_cast<std::size_t>(bounds.height());
		block = std::calloc(1, bytes + 128);
		const std::uintptr_t aligned = (reinterpret_cast<std::uintptr_t>(block) + 63) / 64 * 64;
		data = reinterpret_cast<std::uint8_t*>(aligned + misalign);
	}
	DeviceFrame(const DeviceFrame&) = delete;
	DeviceFrame& operator=(const DeviceFrame&) = delete;
	~DeviceFrame() { std::free(block); }

	ImageView view() const
	{
		ImageView v;
		v.desc = desc;
		v.data = data;
		v.rowBytes = static_cast<std::ptrdiff_t>(pitch);
		return v;
	}
	KernelImage image(void* stream = nullptr) const
	{
		KernelImage k;
		k.connected = true;
		k.gpu.api = GpuApi::Cuda;
		k.gpu.queue = stream;
		k.gpu.handle = data;
		k.gpu.desc = desc;
		k.gpu.rowBytes = static_cast<std::ptrdiff_t>(pitch);
		return k;
	}
	void fill()
	{
		const ImageView v = view();
		for (int y = desc.bounds.y1; y < desc.bounds.y2; ++y) {
			for (int x = desc.bounds.x1; x < desc.bounds.x2; ++x) {
				for (std::size_t c = 0; c < componentCount(desc.components); ++c) {
					writeComponent(v.pixel(x, y), desc.depth, c, static_cast<float>(x + y * 3 + static_cast<int>(c)) / 64.0f);
				}
			}
		}
	}
};

std::string fixture(const char* name)
{
	std::ifstream in(std::filesystem::path(OFXGRIP_KERNEL_FIXTURES) / name, std::ios::binary);
	std::stringstream text;
	text << in.rdbuf();
	return text.str();
}

// GripInspect's parameter IDs (its metadata block).
enum : ParameterId { kRadius = 1, kGain = 2, kMode = 9, kTaps = 10, kFill = 11, kRamp = 12, kMask = 13 };

/*! The inspect kernel as a CUDA build: the checked-in CUDA layout with a stand-in for the PTX,
    which only an NVIDIA toolchain produces. */
struct CudaInspect {
	KernelMetadata metadata;
	KernelLayout layout;
	KernelBindingPlan plan;
	KernelImplementation implementation;

	CudaInspect()
	{
		const KernelRecord record = kernelRecordFor(OFXGRIP_KERNEL(GripInspect));
		Error e = KernelMetadata::scan(record.slangSource, metadata);
		EXPECT_TRUE(e.ok()) << e.describe();
		implementation.api = GpuApi::Cuda;
		implementation.universal = true;
		implementation.source = "// stand-in PTX";
		implementation.layoutJson = fixture("GripInspect.cuda.json");
		implementation.entryPoint = "fxGripKernel";
		e = KernelLayout::parse(implementation.layoutJson, layout);
		EXPECT_TRUE(e.ok()) << e.describe();
		e = KernelBindingPlan::resolve(layout, metadata, plan);
		EXPECT_TRUE(e.ok()) << e.describe();
	}

	KernelDispatch dispatch(const DeviceFrame& destination, void* stream = nullptr) const
	{
		KernelValueMap values;
		values[kRadius] = Value(3.0);
		values[kGain] = Value(0.5);
		values[kMode] = Value(7);
		values[kTaps] = Value(2);
		values[kFill] = Value(0.125);
		KernelDispatch d;
		d.layout = &layout;
		d.implementation = &implementation;
		d.plan = &plan;
		d.cacheKey = "ofxgrip.tests.cuda";
		d.uniforms = packKernelUniforms(layout, plan, values, 1.0);
		d.constants = packKernelConstants(plan, values, 1.0);
		d.destination = destination.image(stream);
		return d;
	}
};

template <typename T>
T globalAt(const Fake& fake, std::size_t offset)
{
	T value{};
	std::memcpy(&value, fake.globals.data() + offset, sizeof value);
	return value;
}

class CudaBackend : public ::testing::Test {
protected:
	void SetUp() override
	{
		gFake = &fake_;
		driver_ = fakeDriver();
	}
	void TearDown() override { gFake = nullptr; }
	Fake fake_;
	CudaDriver driver_;
	CudaInspect inspect_;
};

}  // namespace

TEST(CudaDriver, TheSystemDriverIsAbsentOrComplete)
{
	const CudaDriver* system = CudaDriver::system();
	EXPECT_EQ(system, CudaDriver::system());
	if (system != nullptr) {
		EXPECT_TRUE(system->complete());
	}
	EXPECT_FALSE(CudaDriver{}.complete());
	CudaDriver partial;
	partial.init = [](unsigned) -> CudaResult { return kCudaSuccess; };
	EXPECT_FALSE(partial.complete());
	// A backend over no driver, or over a partial one, is unavailable and says so.
	CudaKernelBackend none(nullptr);
	EXPECT_FALSE(none.available());
	EXPECT_EQ(none.api(), GpuApi::Cuda);
	CudaKernelBackend incomplete(&partial);
	EXPECT_FALSE(incomplete.available());
	CudaInspect inspect;
	DeviceFrame out({0, 0, 8, 8}, BitDepth::Float, Components::RGBA);
	EXPECT_EQ(none.dispatch(inspect.dispatch(out)).code(), ErrorCode::MissingHostFeature);
	CudaKernelBackend systemBackend;
	EXPECT_EQ(systemBackend.available(), system != nullptr);
}

TEST(CudaDriver, ReadsTheToolkitReleaseOfAModule)
{
	EXPECT_EQ(cudaToolkitVersionOf("//\n// Generated by NVIDIA NVVM Compiler\n//\n// Compiler Build ID: CL-39125733\n// Cuda compilation tools, release 13.5, V13.5.37\n// Based on NVVM 7.0.1\n//\n\n.version 9.5\n"), 13050);
	EXPECT_EQ(cudaToolkitVersionOf("// Cuda compilation tools, release 12.8, V12.8.93\r\n"), 12080);
	EXPECT_EQ(cudaToolkitVersionOf("// Cuda compilation tools, release 11.10, V11.10.1\n"), 11100);
	EXPECT_EQ(cudaToolkitVersionOf("// stand-in PTX"), 0);
	EXPECT_EQ(cudaToolkitVersionOf(""), 0);
	EXPECT_EQ(cudaToolkitVersionOf("// Cuda compilation tools, release "), 0);
	EXPECT_EQ(cudaToolkitVersionOf("// Cuda compilation tools, release 13"), 0);
	EXPECT_EQ(cudaToolkitVersionOf("// Cuda compilation tools, release 13."), 0);
	EXPECT_EQ(cudaToolkitVersionOf("// Cuda compilation tools, release x.y"), 0);
	EXPECT_EQ(cudaToolkitVersionOf("// Cuda compilation tools, release 99999999999.1"), 0);
	// The line counts only in the comment block that opens the module.
	EXPECT_EQ(cudaToolkitVersionOf(std::string(2000, ' ') + "// Cuda compilation tools, release 13.5, V13.5.37"), 0);
}

TEST_F(CudaBackend, AcceptsAModuleNoNewerThanTheDriver)
{
	KernelImplementation module;
	module.api = GpuApi::Cuda;
	module.source = "// Cuda compilation tools, release 13.5, V13.5.37\n.version 9.5\n";
	KernelImplementation older = module;
	older.source = "// Cuda compilation tools, release 12.8, V12.8.93\n.version 8.7\n";
	// The fake reports no release, so the load decides.
	EXPECT_EQ(driver_.version(), 0);
	EXPECT_TRUE(CudaKernelBackend(&driver_).accepts(module));
	driver_.driverGetVersion = [](int* version) -> CudaResult {
		*version = 13020;
		return kCudaSuccess;
	};
	EXPECT_EQ(driver_.version(), 13020);
	const CudaKernelBackend backend(&driver_);
	EXPECT_FALSE(backend.accepts(module));
	EXPECT_TRUE(backend.accepts(older));
	// A module that states no release is accepted.
	EXPECT_TRUE(backend.accepts(inspect_.implementation));
	driver_.driverGetVersion = [](int* version) -> CudaResult {
		*version = 13050;
		return kCudaSuccess;
	};
	EXPECT_TRUE(CudaKernelBackend(&driver_).accepts(module));
	driver_.driverGetVersion = [](int*) -> CudaResult { return 1; };
	EXPECT_EQ(driver_.version(), 0);
	driver_.driverGetVersion = [](int* version) -> CudaResult {
		*version = -4;
		return kCudaSuccess;
	};
	EXPECT_EQ(driver_.version(), 0);
	// An unavailable backend accepts nothing.
	EXPECT_FALSE(CudaKernelBackend(nullptr).accepts(older));
}

TEST_F(CudaBackend, BindsTheGlobalsLaunchesAndStoresTheWindow)
{
	const RectI bounds{0, 0, 20, 12};
	const RectI window{4, 2, 17, 11};
	void* stream = reinterpret_cast<void*>(std::uintptr_t{0x5000});
	DeviceFrame out(bounds, BitDepth::Float, Components::RGBA, 32);
	DeviceFrame aligned({0, 0, 16, 8}, BitDepth::Float, Components::RGBA);  // 256-byte rows on a 64-byte boundary
	DeviceFrame fusion({0, 0, 16, 8}, BitDepth::UInt8, Components::RGBA);
	DeviceFrame mask({2, 1, 9, 6}, BitDepth::Half, Components::Alpha, 3);   // an unaligned pitch
	aligned.fill();
	fusion.fill();
	mask.fill();
	KernelDispatch d = inspect_.dispatch(out, stream);
	d.window = window;
	d.pixelScale = {0.5, 0.5};
	KernelImage fusionImage = fusion.image(stream);
	fusionImage.gpu.needsIntermediateCopy = true;  // Q-RESOLVE-031
	d.sources = {aligned.image(stream), fusionImage};
	d.keyedImages[kMask] = mask.image(stream);
	const KernelLayout& layout = inspect_.layout;

	GripTile seenTile;
	Bytes seenUniforms;
	std::map<std::string, FakeObject> seenObjects;
	std::map<std::string, std::vector<std::uint8_t>> seenArrayBytes;
	fake_.onLaunch = [&](Fake& fake) {
		std::memcpy(&seenTile, hostOf(globalAt<CudaDevicePointer>(fake, layout.tileOffset())), sizeof seenTile);
		seenUniforms.resize(layout.uniformsLength());
		std::memcpy(seenUniforms.data(), hostOf(globalAt<CudaDevicePointer>(fake, layout.uniformsOffset())), seenUniforms.size());
		for (const KernelTexture& texture : layout.textures()) {
			const CudaObject object = globalAt<CudaObject>(fake, texture.blockOffset);
			seenObjects[texture.name] = fake.objects.at(object);
			if (FakeArray* array = fake.arrayOf(object)) {
				seenArrayBytes[texture.name] = array->bytes;
			}
		}
		// The stand-in kernel: every texel of the surface becomes (x, y, 0.25, 1).
		FakeArray* surface = fake.arrayOf(globalAt<CudaObject>(fake, layout.destination().blockOffset));
		ASSERT_NE(surface, nullptr);
		for (std::size_t y = 0; y < surface->height; ++y) {
			for (std::size_t x = 0; x < surface->width; ++x) {
				const float texel[4] = {static_cast<float>(x), static_cast<float>(y), 0.25f, 1.0f};
				std::memcpy(surface->bytes.data() + y * surface->rowBytes() + x * 16, texel, sizeof texel);
			}
		}
	};

	{
		CudaKernelBackend backend(&driver_);
		ASSERT_TRUE(backend.available());
		const Error e = backend.dispatch(d);
		ASSERT_TRUE(e.ok()) << e.describe();

		// The module, the function, and the launch.
		ASSERT_EQ(fake_.images.size(), 1u);
		EXPECT_EQ(fake_.images[0], "// stand-in PTX");
		EXPECT_EQ(fake_.launches, 1);
		EXPECT_EQ(fake_.synchronizations, 1);
		EXPECT_EQ(fake_.stream, stream);
		// The uniforms, the tile, and the globals travel on the kernel's stream.
		EXPECT_EQ(fake_.copyStreams, (std::vector<void*>(3, stream)));
		EXPECT_EQ(fake_.grid[0], 2u);  // 13 texels in 8-wide groups
		EXPECT_EQ(fake_.grid[1], 2u);  // 9 texels in 8-high groups
		EXPECT_EQ(fake_.grid[2], 1u);
		EXPECT_EQ(fake_.block[0], 8u);
		EXPECT_EQ(fake_.block[1], 8u);
		EXPECT_EQ(fake_.block[2], 1u);

		// The globals: the packed uniforms, the tile over the window with ascending rows, the
		// constants as plain values.
		EXPECT_EQ(seenUniforms, d.uniforms);
		EXPECT_FLOAT_EQ(seenTile.destinationBounds[0], 4.0f);
		EXPECT_FLOAT_EQ(seenTile.destinationBounds[1], 2.0f);
		EXPECT_FLOAT_EQ(seenTile.destinationBounds[2], 17.0f);
		EXPECT_FLOAT_EQ(seenTile.destinationBounds[3], 11.0f);
		EXPECT_FLOAT_EQ(seenTile.imageBounds[0], 0.0f);
		EXPECT_FLOAT_EQ(seenTile.imageBounds[2], 20.0f);
		EXPECT_FLOAT_EQ(seenTile.imageBounds[3], 12.0f);
		EXPECT_FLOAT_EQ(seenTile.pixelScale[0], 0.5f);
		EXPECT_EQ(seenTile.reserved & kGripTileRowsAscend, kGripTileRowsAscend);
		EXPECT_EQ(seenTile.textureCount, layout.textureCount());
		EXPECT_EQ(globalAt<std::int32_t>(fake_, layout.constantNamed("MODE")->blockOffset), 7);
		EXPECT_EQ(globalAt<std::int32_t>(fake_, layout.constantNamed("TAPS")->blockOffset), 2);
		EXPECT_FLOAT_EQ(globalAt<float>(fake_, layout.constantNamed("FILL")->blockOffset), 0.125f);

		// An aligned frame binds in place.
		const FakeObject& first = seenObjects.at("first");
		EXPECT_FALSE(first.surface);
		EXPECT_EQ(first.resource.type, kCudaResourcePitch2D);
		EXPECT_EQ(hostOf(first.resource.resource.pitch2D.pointer), aligned.data);
		EXPECT_EQ(first.resource.resource.pitch2D.format, kCudaFormatFloat);
		EXPECT_EQ(first.resource.resource.pitch2D.channels, 4u);
		EXPECT_EQ(first.resource.resource.pitch2D.width, 16u);
		EXPECT_EQ(first.resource.resource.pitch2D.height, 8u);
		EXPECT_EQ(first.resource.resource.pitch2D.pitchBytes, aligned.pitch);
		EXPECT_EQ(first.texture.filterMode, kCudaFilterLinear);
		EXPECT_EQ(first.texture.addressMode[0], kCudaAddressClamp);
		EXPECT_EQ(first.texture.addressMode[1], kCudaAddressClamp);
		EXPECT_EQ(first.texture.flags, kCudaNormalizedCoordinates);
		// A frame the host forbids reading in place, and a frame with an unaligned pitch, are
		// copied into arrays of their own depth and layout.
		const FakeObject& second = seenObjects.at("second");
		EXPECT_EQ(second.resource.type, kCudaResourceArray);
		ASSERT_EQ(seenArrayBytes.at("second").size(), 16u * 8u * 4u);
		EXPECT_EQ(std::memcmp(seenArrayBytes.at("second").data(), fusion.data, 16 * 8 * 4), 0);
		EXPECT_EQ(seenObjects.at("mask").resource.type, kCudaResourceArray);
		const std::vector<std::uint8_t>& maskBytes = seenArrayBytes.at("mask");
		ASSERT_EQ(maskBytes.size(), 7u * 5u * 2u);
		for (std::size_t row = 0; row < 5; ++row) {
			EXPECT_EQ(std::memcmp(maskBytes.data() + row * 14, mask.data + row * mask.pitch, 14), 0) << "row " << row;
		}
		// An unbound texture reads one transparent black texel.
		const std::vector<std::uint8_t>& empty = seenArrayBytes.at("ramp");
		EXPECT_EQ(empty, std::vector<std::uint8_t>(16, 0));
		EXPECT_TRUE(seenObjects.at("destination").surface);
		// The tile maps the masked texture over its own bounds.
		const GripTileMap expected = gripTileMapFor(mask.desc.bounds, true);
		const unsigned maskIndex = layout.textureNamed("mask")->mapIndex;
		EXPECT_FLOAT_EQ(seenTile.textures[maskIndex].u[0], expected.u[0]);
		EXPECT_FLOAT_EQ(seenTile.textures[maskIndex].v[2], expected.v[2]);

		// The window holds the kernel's pixels; the rest of the frame is untouched.
		const ImageView v = out.view();
		for (int y = bounds.y1; y < bounds.y2; ++y) {
			for (int x = bounds.x1; x < bounds.x2; ++x) {
				const float r = readComponent(v.pixel(x, y), BitDepth::Float, 0);
				const float g = readComponent(v.pixel(x, y), BitDepth::Float, 1);
				if (window.contains(x, y)) {
					ASSERT_FLOAT_EQ(r, static_cast<float>(x - window.x1)) << x << "," << y;
					ASSERT_FLOAT_EQ(g, static_cast<float>(y - window.y1)) << x << "," << y;
				} else {
					ASSERT_FLOAT_EQ(r, 0.0f) << x << "," << y;
				}
			}
		}
		// Every device resource of the dispatch is released.
		EXPECT_EQ(fake_.liveResources(), 0u);

		// The module is loaded once per context, key, and PTX.
		ASSERT_TRUE(backend.dispatch(d).ok());
		EXPECT_EQ(fake_.images.size(), 1u);
		EXPECT_EQ(backend.cachedModuleCount(), 1u);
		KernelDispatch other = d;
		other.cacheKey = "ofxgrip.tests.cuda.other";
		ASSERT_TRUE(backend.dispatch(other).ok());
		EXPECT_EQ(fake_.images.size(), 2u);
		void* first1000 = fake_.current;
		fake_.current = reinterpret_cast<void*>(std::uintptr_t{0x1100});
		ASSERT_TRUE(backend.dispatch(d).ok());
		EXPECT_EQ(fake_.images.size(), 3u);
		EXPECT_EQ(backend.cachedModuleCount(), 3u);
		fake_.current = first1000;
		EXPECT_EQ(fake_.unloads, 0);

		// Releasing the device state unloads the modules of the context that is current, and
		// leaves the others to their context. The next dispatch loads its module again.
		backend.releaseDeviceState();
		EXPECT_EQ(fake_.unloads, 2);
		EXPECT_EQ(backend.cachedModuleCount(), 0u);
		backend.releaseDeviceState();
		EXPECT_EQ(fake_.unloads, 2);
		ASSERT_TRUE(backend.dispatch(d).ok());
		EXPECT_EQ(fake_.images.size(), 4u);
		EXPECT_EQ(backend.cachedModuleCount(), 1u);
	}
	// The backend's end releases what is left.
	EXPECT_EQ(fake_.unloads, 3);
}

TEST_F(CudaBackend, BindsAMisalignedFrameThroughAnArray)
{
	DeviceFrame out({0, 0, 8, 8}, BitDepth::Float, Components::RGBA);
	DeviceFrame odd({0, 0, 8, 8}, BitDepth::Float, Components::RGBA, 0, 4);  // off the texture alignment
	odd.fill();
	KernelDispatch d = inspect_.dispatch(out);
	d.sources = {odd.image()};
	int firstType = -1;
	fake_.onLaunch = [&](Fake& fake) { firstType = fake.objects.at(globalAt<CudaObject>(fake, inspect_.layout.textureNamed("first")->blockOffset)).resource.type; };
	CudaKernelBackend backend(&driver_);
	ASSERT_TRUE(backend.dispatch(d).ok());
	EXPECT_EQ(firstType, kCudaResourceArray);
	// A device that reports no alignment never binds in place.
	fake_.textureAlignment = 0;
	KernelDispatch again = inspect_.dispatch(out);
	again.cacheKey = "ofxgrip.tests.cuda.noalignment";
	DeviceFrame aligned({0, 0, 8, 8}, BitDepth::Float, Components::RGBA);
	again.sources = {aligned.image()};
	firstType = -1;
	ASSERT_TRUE(backend.dispatch(again).ok());
	EXPECT_EQ(firstType, kCudaResourceArray);
}

TEST_F(CudaBackend, AScratchImageIsDeviceMemoryItsOwnerFrees)
{
	CudaKernelBackend backend(&driver_);
	DeviceFrame like({0, 0, 8, 8}, BitDepth::UInt8, Components::RGBA);
	void* stream = reinterpret_cast<void*>(std::uintptr_t{0x77});
	const std::size_t before = fake_.memory.size();
	KernelImage scratch;
	ASSERT_TRUE(backend.makeScratch(like.image(stream), {2, 1, 7, 5}, scratch).ok());
	EXPECT_EQ(fake_.memory.size(), before + 1);
	EXPECT_TRUE(scratch.connected);
	EXPECT_EQ(scratch.gpu.api, GpuApi::Cuda);
	EXPECT_EQ(scratch.gpu.queue, stream);
	EXPECT_NE(scratch.gpu.handle, nullptr);
	EXPECT_EQ(scratch.bounds(), (RectI{2, 1, 7, 5}));
	EXPECT_EQ(scratch.desc().depth, BitDepth::Float);
	EXPECT_EQ(scratch.desc().components, Components::RGBA);
	EXPECT_EQ(scratch.gpu.rowBytes, 5 * 16);
	// A copy shares the memory. The last copy frees it.
	KernelImage copy = scratch;
	scratch = KernelImage{};
	EXPECT_EQ(fake_.memory.size(), before + 1);
	copy = KernelImage{};
	EXPECT_EQ(fake_.memory.size(), before);

	KernelImage none;
	EXPECT_EQ(backend.makeScratch(like.image(stream), RectI{}, none).code(), ErrorCode::InvalidParameter);
	EXPECT_EQ(backend.makeScratch(KernelImage{}, {0, 0, 4, 4}, none).code(), ErrorCode::InvalidParameter);
	fake_.failOn = "memAlloc";
	EXPECT_EQ(backend.makeScratch(like.image(stream), {0, 0, 4, 4}, none).code(), ErrorCode::Memory);
	CudaKernelBackend absent(nullptr);
	EXPECT_EQ(absent.makeScratch(like.image(stream), {0, 0, 4, 4}, none).code(), ErrorCode::MissingHostFeature);
}

TEST_F(CudaBackend, AnUploadCopiesBottomUpAndTopDownPixelsOnTheFramesStream)
{
	CudaKernelBackend backend(&driver_);
	DeviceFrame like({0, 0, 8, 8}, BitDepth::Float, Components::RGBA);
	void* stream = reinterpret_cast<void*>(std::uintptr_t{0x77});
	const RectI bounds{2, 1, 6, 4};
	ImageDesc desc;
	desc.bounds = bounds;
	desc.regionOfDefinition = bounds;
	desc.premultiplication = Premultiplication::Unpremultiplied;
	ImageBuffer pixels(desc);
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		for (int x = bounds.x1; x < bounds.x2; ++x) {
			for (std::size_t c = 0; c < 4; ++c) {
				writeComponent(pixels.view().pixel(x, y), BitDepth::Float, c, static_cast<float>(y * 100 + x * 10) + static_cast<float>(c));
			}
		}
	}
	const std::size_t rowLength = desc.minimumRowBytes();
	std::vector<std::uint8_t> flipped(rowLength * static_cast<std::size_t>(bounds.height()));
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		std::memcpy(flipped.data() + static_cast<std::size_t>(bounds.y2 - 1 - y) * rowLength, pixels.view().pixel(bounds.x1, y), rowLength);
	}
	ImageView topDown;
	topDown.desc = desc;
	topDown.data = flipped.data() + static_cast<std::size_t>(bounds.height() - 1) * rowLength;
	topDown.rowBytes = -static_cast<std::ptrdiff_t>(rowLength);

	for (const ImageView& view : {pixels.view(), topDown}) {
		KernelImage uploaded;
		ASSERT_TRUE(backend.uploadImage(like.image(stream), view, uploaded).ok());
		EXPECT_EQ(uploaded.gpu.queue, stream);
		ASSERT_EQ(driver_.streamSynchronize(stream), kCudaSuccess);
		EXPECT_EQ(uploaded.bounds(), bounds);
		EXPECT_EQ(uploaded.desc().premultiplication, Premultiplication::Unpremultiplied);
		const std::uint8_t* device = hostOf(static_cast<CudaDevicePointer>(reinterpret_cast<std::uintptr_t>(uploaded.gpu.handle)));
		for (int y = bounds.y1; y < bounds.y2; ++y) {
			const auto* row = reinterpret_cast<const float*>(device + static_cast<std::size_t>(y - bounds.y1) * static_cast<std::size_t>(uploaded.gpu.rowBytes));
			EXPECT_EQ(row[0], static_cast<float>(y * 100 + bounds.x1 * 10));
			EXPECT_EQ(row[(bounds.width() - 1) * 4 + 3], static_cast<float>(y * 100 + (bounds.x2 - 1) * 10 + 3));
		}
	}

	KernelImage none;
	ImageDesc bytes = desc;
	bytes.depth = BitDepth::UInt8;
	ImageBuffer wrongDepth(bytes);
	EXPECT_EQ(backend.uploadImage(like.image(stream), wrongDepth.view(), none).code(), ErrorCode::InvalidParameter);
	const std::size_t before = fake_.memory.size();
	fake_.failOn = "memcpy2DAsync";
	EXPECT_FALSE(backend.uploadImage(like.image(stream), pixels.view(), none).ok());
	EXPECT_FALSE(none.connected);
	EXPECT_EQ(fake_.memory.size(), before);
}

TEST_F(CudaBackend, RefusesWhatItCannotRun)
{
	CudaKernelBackend backend(&driver_);
	DeviceFrame out({0, 0, 8, 8}, BitDepth::Float, Components::RGBA);
	// A slot layout.
	KernelLayout metal;
	ASSERT_TRUE(KernelLayout::parse(fixture("GripInspect.metal.json"), metal).ok());
	KernelDispatch slots = inspect_.dispatch(out);
	slots.layout = &metal;
	EXPECT_EQ(backend.dispatch(slots).code(), ErrorCode::InvalidParameter);
	// A CPU destination, a frame with no memory, a frame of another API.
	KernelDispatch cpu = inspect_.dispatch(out);
	cpu.destination = KernelImage{};
	EXPECT_EQ(backend.dispatch(cpu).code(), ErrorCode::InvalidParameter);
	KernelDispatch noHandle = inspect_.dispatch(out);
	noHandle.destination.gpu.handle = nullptr;
	EXPECT_EQ(backend.dispatch(noHandle).code(), ErrorCode::InvalidParameter);
	// The emitted kernel writes four components.
	DeviceFrame alpha({0, 0, 8, 8}, BitDepth::Float, Components::Alpha);
	EXPECT_EQ(backend.dispatch(inspect_.dispatch(alpha)).code(), ErrorCode::Format);
	// An empty window is a successful no-op; an abort cancels before anything is loaded.
	KernelDispatch empty = inspect_.dispatch(out);
	empty.window = {40, 40, 50, 50};
	EXPECT_TRUE(backend.dispatch(empty).ok());
	KernelDispatch aborted = inspect_.dispatch(out);
	aborted.abort = []() { return true; };
	EXPECT_TRUE(backend.dispatch(aborted).isCancellation());
	EXPECT_TRUE(fake_.images.empty());
	// No current context.
	void* context = fake_.current;
	fake_.current = nullptr;
	EXPECT_EQ(backend.dispatch(inspect_.dispatch(out)).code(), ErrorCode::MissingHostFeature);
	fake_.current = context;
	// Sources the backend cannot bind: an RGB frame, a CPU view, a frame of another API.
	DeviceFrame rgb({0, 0, 8, 8}, BitDepth::Float, Components::RGB);
	KernelDispatch rgbSource = inspect_.dispatch(out);
	rgbSource.sources = {rgb.image()};
	EXPECT_EQ(backend.dispatch(rgbSource).code(), ErrorCode::Format);
	ImageBuffer cpuBuffer(out.desc);
	KernelDispatch cpuSource = inspect_.dispatch(out);
	KernelImage cpuImage;
	cpuImage.connected = true;
	cpuImage.cpu = cpuBuffer.view();
	cpuSource.sources = {cpuImage};
	EXPECT_EQ(backend.dispatch(cpuSource).code(), ErrorCode::InvalidParameter);
	KernelDispatch metalSource = inspect_.dispatch(out);
	KernelImage metalImage = out.image();
	metalImage.gpu.api = GpuApi::Metal;
	metalSource.sources = {metalImage};
	EXPECT_EQ(backend.dispatch(metalSource).code(), ErrorCode::InvalidParameter);
	EXPECT_EQ(fake_.liveResources(), 0u);
	// A module whose function or globals do not match the layout.
	fake_.function = "anotherKernel";
	KernelDispatch wrongEntry = inspect_.dispatch(out);
	wrongEntry.cacheKey = "ofxgrip.tests.cuda.entry";
	EXPECT_EQ(backend.dispatch(wrongEntry).code(), ErrorCode::Render);
	fake_.function = "fxGripKernel";
	fake_.globals.resize(8);
	KernelDispatch small = inspect_.dispatch(out);
	small.cacheKey = "ofxgrip.tests.cuda.small";
	const Error tooSmall = backend.dispatch(small);
	EXPECT_EQ(tooSmall.code(), ErrorCode::InvalidParameter);
	EXPECT_NE(tooSmall.describe().find("rebuild the PTX"), std::string::npos) << tooSmall.describe();
	// Neither mismatched module is kept; the one the refused sources loaded is.
	EXPECT_EQ(backend.cachedModuleCount(), 1u);
}

TEST_F(CudaBackend, StoresTheResultInTheFramesOwnDepth)
{
	const RectI bounds{0, 0, 20, 12};
	const RectI window{4, 2, 17, 11};
	void* stream = reinterpret_cast<void*>(std::uintptr_t{0x5000});
	const auto colorAt = [](int x, int y) { return std::array<float, 4>{static_cast<float>(x) / 16, static_cast<float>(y) / 16, 1.5f, 1}; };
	// The stand-in kernel. Row 0 of the surface is the window's lowest row.
	fake_.onLaunch = [&](Fake& fake) {
		FakeArray* surface = fake.arrayOf(globalAt<CudaObject>(fake, inspect_.layout.destination().blockOffset));
		ASSERT_NE(surface, nullptr);
		for (std::size_t y = 0; y < surface->height; ++y) {
			for (std::size_t x = 0; x < surface->width; ++x) {
				const std::array<float, 4> texel = colorAt(static_cast<int>(x), static_cast<int>(y));
				std::memcpy(surface->bytes.data() + y * surface->rowBytes() + x * sizeof texel, texel.data(), sizeof texel);
			}
		}
	};
	CudaKernelBackend backend(&driver_);
	for (BitDepth depth : {BitDepth::Half, BitDepth::UInt8, BitDepth::UInt16}) {
		SCOPED_TRACE(std::string(toString(depth)));
		DeviceFrame out(bounds, depth, Components::RGBA, 32);
		out.fill();
		ImageBuffer expected(out.desc);
		ASSERT_TRUE(expected.view().copyFrom(out.view()).ok());
		for (int y = window.y1; y < window.y2; ++y) {
			for (int x = window.x1; x < window.x2; ++x) {
				const std::array<float, 4> color = colorAt(x - window.x1, y - window.y1);
				for (std::size_t c = 0; c < 4; ++c) {
					writeComponent(expected.view().pixel(x, y), depth, c, color[c]);
				}
			}
		}
		KernelDispatch d = inspect_.dispatch(out, stream);
		d.window = window;
		const Error e = backend.dispatch(d);
		ASSERT_TRUE(e.ok()) << e.describe();
		EXPECT_TRUE(fake_.pending.empty()) << "the frame is complete when the dispatch returns";
		for (int y = bounds.y1; y < bounds.y2; ++y) {
			ASSERT_EQ(std::memcmp(expected.view().pixel(0, y), out.view().pixel(0, y), out.desc.minimumRowBytes()), 0) << "row " << y;
		}
	}
	EXPECT_EQ(fake_.liveResources(), 0u);
	// Each copy and each wait of the way through host memory can fail.
	for (const auto& [function, call] : {std::pair{"memcpy2DAsync", 0}, std::pair{"memcpy2DAsync", 1}, std::pair{"streamSynchronize", 0}, std::pair{"streamSynchronize", 1}}) {
		SCOPED_TRACE(std::string(function) + " call " + std::to_string(call));
		Fake fresh;
		gFake = &fresh;
		fresh.failOn = function;
		fresh.failAfter = call;
		CudaKernelBackend failing(&driver_);
		DeviceFrame out(bounds, BitDepth::Half, Components::RGBA);
		EXPECT_EQ(failing.dispatch(inspect_.dispatch(out, stream)).code(), ErrorCode::Render);
		EXPECT_EQ(fresh.liveResources(), 0u);
	}
	gFake = &fake_;
}

TEST_F(CudaBackend, ReleasesEverythingWhenTheDriverFails)
{
	DeviceFrame out({0, 0, 8, 8}, BitDepth::Float, Components::RGBA);
	DeviceFrame aligned({0, 0, 8, 8}, BitDepth::Float, Components::RGBA);
	DeviceFrame copied({0, 0, 8, 8}, BitDepth::Float, Components::RGBA, 4);
	struct Case {
		const char* function;
		int call;
		ErrorCode code;
	};
	const Case cases[] = {
	    {"ctxGetCurrent", 0, ErrorCode::MissingHostFeature},
	    {"moduleLoadData", 0, ErrorCode::Render},
	    {"moduleGetFunction", 0, ErrorCode::Render},
	    {"moduleGetGlobal", 0, ErrorCode::Render},
	    {"memAlloc", 0, ErrorCode::Memory},
	    {"texObjectCreate", 0, ErrorCode::Render},   // the in-place source
	    {"texObjectCreate", 1, ErrorCode::Render},   // the copied source
	    {"texObjectCreate", 2, ErrorCode::Render},   // an unbound texture
	    {"arrayCreate", 0, ErrorCode::Render},       // the copied source's array
	    {"arrayCreate", 1, ErrorCode::Render},       // an unbound texture's texel
	    {"arrayCreate", 3, ErrorCode::Render},       // the destination's staging array
	    {"memcpy2DAsync", 0, ErrorCode::Render},     // the copied source
	    {"memcpy2DAsync", 1, ErrorCode::Render},     // the store into the host's frame
	    {"memcpy2D", 0, ErrorCode::Render},          // the clear of an unbound texture
	    {"surfObjectCreate", 0, ErrorCode::Render},
	    {"memcpyHtoDAsync", 0, ErrorCode::Render},   // the uniforms
	    {"memcpyHtoDAsync", 1, ErrorCode::Render},   // the tile
	    {"memcpyHtoDAsync", 2, ErrorCode::Render},   // the globals
	    {"launchKernel", 0, ErrorCode::Render},
	    {"streamSynchronize", 0, ErrorCode::Render},
	};
	int index = 0;
	for (const Case& c : cases) {
		Fake fresh;
		gFake = &fresh;
		fresh.failOn = c.function;
		fresh.failAfter = c.call;
		CudaKernelBackend backend(&driver_);
		KernelDispatch d = inspect_.dispatch(out);
		d.cacheKey = "ofxgrip.tests.cuda.fail" + std::to_string(index++);
		d.sources = {aligned.image(), copied.image()};
		const Error e = backend.dispatch(d);
		EXPECT_EQ(e.code(), c.code) << c.function << " call " << c.call << ": " << e.describe();
		EXPECT_EQ(fresh.liveResources(), 0u) << c.function << " call " << c.call;
		if (!fresh.copyStreams.empty() && fresh.failOn != "streamSynchronize") {
			EXPECT_EQ(fresh.synchronizations, 1) << "the copies end before their memory is freed";
		}
		if (fresh.launches > 0 && fresh.failOn != "streamSynchronize") {
			EXPECT_EQ(fresh.synchronizations, 1) << "the kernel ends before its array is freed";
		}
		if (c.code == ErrorCode::Render) {
			EXPECT_NE(e.describe().find("CUDA_ERROR_OUT_OF_MEMORY"), std::string::npos) << e.describe();
		}
	}
	gFake = &fake_;
}

TEST_F(CudaBackend, WatermarkCompositesBetweenTwoCopies)
{
	WatermarkConfiguration configuration = WatermarkConfiguration::unlicensed("I");
	configuration.angleDegrees = 0;
	configuration.fontSize = 216;
	configuration.color = {1, 0, 0, 1};
	configuration.opacity = 1.0;
	const Watermark mark(configuration);
	const RectI bounds{0, 0, 70, 70};
	const RectI window{10, 20, 60, 50};
	for (BitDepth depth : {BitDepth::Float, BitDepth::Half, BitDepth::UInt8, BitDepth::UInt16}) {
		DeviceFrame device(bounds, depth, Components::RGBA, 12);
		device.fill();
		ImageBuffer expected(device.desc);
		ASSERT_TRUE(expected.view().copyFrom(device.view()).ok());
		mark.composite(expected.view(), window, {70, 70});
		GpuImage frame = device.image(reinterpret_cast<void*>(std::uintptr_t{0x7000})).gpu;
		const Error e = cudaWatermark(frame, window, {70, 70}, {}, mark, &driver_);
		ASSERT_TRUE(e.ok()) << e.describe();
		const ImageView a = expected.view();
		const ImageView b = device.view();
		for (int y = bounds.y1; y < bounds.y2; ++y) {
			ASSERT_EQ(std::memcmp(a.pixel(0, y), b.pixel(0, y), device.desc.minimumRowBytes()), 0) << toString(depth) << " row " << y;
		}
	}
	EXPECT_EQ(fake_.synchronizations, 8) << "before the frame is read, and after it is written";
	EXPECT_TRUE(fake_.pending.empty());
	EXPECT_EQ(fake_.liveResources(), 0u);

	DeviceFrame device(bounds, BitDepth::Float, Components::RGBA);
	GpuImage frame = device.image().gpu;
	// Nothing to do: an empty mark, a window off the frame.
	EXPECT_TRUE(cudaWatermark(frame, window, {70, 70}, {}, Watermark(WatermarkConfiguration{}), &driver_).ok());
	EXPECT_TRUE(cudaWatermark(frame, {100, 100, 120, 120}, {70, 70}, {}, mark, &driver_).ok());
	// Frames the path refuses.
	GpuImage metal = frame;
	metal.api = GpuApi::Metal;
	EXPECT_EQ(cudaWatermark(metal, window, {70, 70}, {}, mark, &driver_).code(), ErrorCode::Format);
	GpuImage empty = frame;
	empty.handle = nullptr;
	EXPECT_EQ(cudaWatermark(empty, window, {70, 70}, {}, mark, &driver_).code(), ErrorCode::Format);
	CudaDriver partial;
	EXPECT_EQ(cudaWatermark(frame, window, {70, 70}, {}, mark, &partial).code(), ErrorCode::MissingHostFeature);
	if (CudaDriver::system() == nullptr) {
		EXPECT_EQ(cudaWatermark(frame, window, {70, 70}, {}, mark).code(), ErrorCode::MissingHostFeature);
	}
	// Each driver failure is reported.
	fake_.failOn = "streamSynchronize";
	EXPECT_EQ(cudaWatermark(frame, window, {70, 70}, {}, mark, &driver_).code(), ErrorCode::Render);
	fake_.calls.clear();
	fake_.failOn = "memcpy2D";
	EXPECT_EQ(cudaWatermark(frame, window, {70, 70}, {}, mark, &driver_).code(), ErrorCode::Render);
	fake_.failOn = "memcpy2DAsync";
	EXPECT_EQ(cudaWatermark(frame, window, {70, 70}, {}, mark, &driver_).code(), ErrorCode::Render);
	fake_.calls.clear();
	fake_.failOn = "streamSynchronize";
	fake_.failAfter = 1;
	EXPECT_EQ(cudaWatermark(frame, window, {70, 70}, {}, mark, &driver_).code(), ErrorCode::Render);
}

TEST_F(CudaBackend, ADispatchLeavesNoCopyUnfinished)
{
	DeviceFrame out({0, 0, 8, 8}, BitDepth::Float, Components::RGBA);
	DeviceFrame copied({0, 0, 8, 8}, BitDepth::Float, Components::RGBA, 4);
	CudaKernelBackend backend(&driver_);
	for (void* stream : {static_cast<void*>(nullptr), reinterpret_cast<void*>(std::uintptr_t{0x5000})}) {
		KernelDispatch d = inspect_.dispatch(out, stream);
		d.sources = {copied.image(stream)};
		const Error e = backend.dispatch(d);
		ASSERT_TRUE(e.ok()) << e.describe();
		EXPECT_TRUE(fake_.pending.empty()) << (stream != nullptr ? "the host's stream" : "no stream");
	}
}

// Q-RESOLVE-058: the host's copy into the source is on a stream the render never sees.
TEST_F(CudaBackend, AHostWithoutAStreamIsWaitedFor)
{
	DeviceFrame host({0, 0, 4, 4}, BitDepth::Float, Components::RGBA);
	DeviceFrame source({0, 0, 4, 4}, BitDepth::Float, Components::RGBA);
	host.fill();
	void* own = reinterpret_cast<void*>(std::uintptr_t{0x6000});
	CudaMemcpy2D copy;
	copy.sourceType = copy.destinationType = kCudaMemoryDevice;
	copy.sourceDevice = static_cast<CudaDevicePointer>(reinterpret_cast<std::uintptr_t>(host.data));
	copy.destinationDevice = static_cast<CudaDevicePointer>(reinterpret_cast<std::uintptr_t>(source.data));
	copy.sourcePitch = copy.destinationPitch = copy.widthBytes = host.pitch;
	copy.height = 4;
	const std::size_t bytes = host.pitch * 4;
	ASSERT_EQ(driver_.memcpy2DAsync(&copy, own), kCudaSuccess);
	ASSERT_EQ(driver_.streamSynchronize(nullptr), kCudaSuccess);
	EXPECT_NE(std::memcmp(source.data, host.data, bytes), 0) << "the default stream does not wait for the host's";

	// A host that hands out its stream has ordered its work on it.
	EXPECT_TRUE(cudaFinishHostWork(own, &driver_).ok());
	EXPECT_EQ(fake_.contextWaits, 0);
	EXPECT_TRUE(cudaFinishHostWork(nullptr, &driver_).ok());
	EXPECT_EQ(fake_.contextWaits, 1);
	EXPECT_EQ(std::memcmp(source.data, host.data, bytes), 0);

	fake_.failOn = "ctxSynchronize";
	EXPECT_EQ(cudaFinishHostWork(nullptr, &driver_).code(), ErrorCode::Render);
	// Nothing to wait for: no current context, an incomplete driver.
	fake_.current = nullptr;
	EXPECT_TRUE(cudaFinishHostWork(nullptr, &driver_).ok());
	const CudaDriver partial;
	EXPECT_TRUE(cudaFinishHostWork(nullptr, &partial).ok());
	EXPECT_EQ(fake_.contextWaits, 1);
}

TEST_F(CudaBackend, ALiveImageIsTheOneTheCpuPublishes)
{
	const auto shared = std::make_shared<LiveImageFeed>(2, 32);
	LiveImageFeed& feed = *shared;
	const auto strip = std::make_shared<LiveImageView>(shared);
	const RectI bounds{-3, 4, 97, 64};
	DeviceFrame device(bounds, BitDepth::Half, Components::RGBA, 24);
	device.fill();
	const GpuImage frame = device.image(reinterpret_cast<void*>(std::uintptr_t{0x7000})).gpu;
	// Nothing touches the driver while no view shows the feed.
	EXPECT_TRUE(cudaLiveImage(feed, 0, frame, &driver_).ok());
	EXPECT_EQ(fake_.synchronizations, 0);
	strip->movedToWindow(true);
	const Error e = cudaLiveImage(feed, 0, frame, &driver_);
	ASSERT_TRUE(e.ok()) << e.describe();
	EXPECT_EQ(fake_.synchronizations, 1);
	ASSERT_TRUE(feed.publish(1, device.view()));
	ASSERT_NE(feed.frame(0), nullptr);
	EXPECT_EQ(feed.frame(0)->pixels.bytes(), feed.frame(1)->pixels.bytes());
	EXPECT_EQ(feed.frame(0)->source, device.desc);

	EXPECT_EQ(cudaLiveImage(feed, 2, frame, &driver_).code(), ErrorCode::BadIndex);
	GpuImage bad = frame;
	bad.api = GpuApi::Metal;
	EXPECT_EQ(cudaLiveImage(feed, 0, bad, &driver_).code(), ErrorCode::Format);
	bad = frame;
	bad.rowBytes = 8;
	EXPECT_EQ(cudaLiveImage(feed, 0, bad, &driver_).code(), ErrorCode::Format);
	CudaDriver partial;
	EXPECT_EQ(cudaLiveImage(feed, 0, frame, &partial).code(), ErrorCode::MissingHostFeature);
	for (const char* call : {"streamSynchronize", "memcpy2D"}) {
		fake_.calls.clear();
		fake_.failOn = call;
		fake_.failAfter = 0;
		EXPECT_EQ(cudaLiveImage(feed, 0, frame, &driver_).code(), ErrorCode::Render) << call;
	}
}
