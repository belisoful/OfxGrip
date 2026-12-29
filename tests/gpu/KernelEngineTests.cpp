// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The kernel engine over the two fixture kernels: the CPU backend on every platform, the Metal
// backend on macOS, the Vulkan backend where a device opens, the CUDA backend where an NVIDIA
// device and the kernels' PTX exist, and the conformance between them: the same dispatch
// produces the same pixels.
#include <ofxgrip/gpu/CpuKernelBackend.hpp>
#include <ofxgrip/gpu/CudaDriver.hpp>
#include <ofxgrip/gpu/CudaKernelBackend.hpp>
#include <ofxgrip/gpu/CudaLiveImage.hpp>
#include <ofxgrip/gpu/CudaWatermark.hpp>
#include <ofxgrip/gpu/KernelCpu.hpp>
#include <ofxgrip/gpu/KernelEngine.hpp>
#include <ofxgrip/core/Gradient.hpp>
#include <ofxgrip/core/KernelMetadata.hpp>
#include <ofxgrip/core/KernelTile.hpp>
#include <ofxgrip/core/Watermark.hpp>

#include "CudaDeviceContext.hpp"

#if defined(OFXGRIP_HAS_METAL)
#include <ofxgrip/gpu/MetalBackend.hpp>
#include <ofxgrip/gpu/MetalKernelBackend.hpp>
#endif
#if defined(OFXGRIP_HAS_OPENCL)
#include <ofxgrip/gpu/OpenCLBackend.hpp>
#include <ofxgrip/gpu/OpenCLKernelBackend.hpp>
#endif
#if defined(OFXGRIP_HAS_VULKAN)
#include <ofxgrip/gpu/VulkanBackend.hpp>
#include <ofxgrip/gpu/VulkanKernelBackend.hpp>
#endif

#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <numbers>
#include <thread>

OFXGRIP_DECLARE_KERNEL(GripBlur);
OFXGRIP_DECLARE_KERNEL(GripInspect);
OFXGRIP_DECLARE_KERNEL(GripShapes);
OFXGRIP_DECLARE_KERNEL(Soften);

using namespace ofxgrip;

namespace {

/*! A fake threading service that really runs in parallel. */
class Threads final : public ThreadingService {
public:
	unsigned cpuCount() override { return 3; }
	Error parallelFor(unsigned count, const std::function<void(unsigned, unsigned)>& work) override
	{
		std::vector<std::thread> pool;
		for (unsigned i = 1; i < count; ++i) {
			pool.emplace_back([&work, i, count]() { work(i, count); });
		}
		work(0, count);
		for (std::thread& t : pool) {
			t.join();
		}
		return Error::none();
	}
	bool isSpawnedThread() override { return false; }
};

/*! A kernel resolved for one API, with its layout and plan. */
struct Prepared {
	KernelRecord record;
	KernelCatalog catalog;
	KernelMetadata metadata;
	KernelLayout layout;
	KernelBindingPlan plan;
	const KernelImplementation* implementation{nullptr};

	Prepared(const EmbeddedKernel& kernel, GpuApi api) : record(kernelRecordFor(kernel))
	{
		Error e = KernelMetadata::scan(record.slangSource, metadata);
		EXPECT_TRUE(e.ok()) << e.describe();
		catalog.add(record);
		implementation = catalog.resolve(record.name, api, "", "");
		if (implementation == nullptr) {
			return;
		}
		e = KernelLayout::parse(implementation->layoutJson, layout);
		EXPECT_TRUE(e.ok()) << e.describe();
		e = KernelBindingPlan::resolve(layout, metadata, plan);
		EXPECT_TRUE(e.ok()) << e.describe();
	}

	KernelDispatch dispatch(const KernelValueMap& values, double pixelScale = 1.0) const
	{
		KernelDispatch d;
		d.layout = &layout;
		d.implementation = implementation;
		d.plan = &plan;
		d.cacheKey = "ofxgrip.tests." + record.name;
		d.uniforms = packKernelUniforms(layout, plan, values, pixelScale);
		d.constants = packKernelConstants(plan, values, pixelScale);
		d.pixelScale = {pixelScale, pixelScale};
		return d;
	}
};

ImageBuffer image(const RectI& bounds, BitDepth depth, Components components = Components::RGBA)
{
	ImageDesc desc;
	desc.bounds = bounds;
	desc.regionOfDefinition = bounds;
	desc.depth = depth;
	desc.components = components;
	return ImageBuffer(desc);
}

/*! A ramp: r = x / width, g = y / height, b = 0.25, a = 1. */
ImageBuffer ramp(const RectI& bounds, BitDepth depth, Components components = Components::RGBA)
{
	ImageBuffer out = image(bounds, depth, components);
	const ImageView v = out.view();
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		for (int x = bounds.x1; x < bounds.x2; ++x) {
			const float values[4] = {static_cast<float>(x - bounds.x1) / static_cast<float>(bounds.width()), static_cast<float>(y - bounds.y1) / static_cast<float>(bounds.height()), 0.25f, 1.0f};
			for (std::size_t c = 0; c < componentCount(components); ++c) {
				writeComponent(v.pixel(x, y), depth, c, components == Components::Alpha ? 0.75f : values[c]);
			}
		}
	}
	return out;
}

KernelImage cpuImage(ImageBuffer& buffer, bool connected = true)
{
	KernelImage k;
	k.connected = connected;
	k.cpu = buffer.view();
	return k;
}

float at(const ImageBuffer& buffer, int x, int y, std::size_t c)
{
	return readComponent(buffer.view().pixel(x, y), buffer.desc().depth, c);
}

// GripInspect's parameter IDs (its metadata block).
enum : ParameterId { kRadius = 1, kGain = 2, kCenter = 3, kInvert = 4, kCount = 5, kLevel = 6, kSmall = 7, kByte = 8, kMode = 9, kTaps = 10, kFill = 11, kRamp = 12, kMask = 13 };

KernelValueMap inspectValues(int mode)
{
	KernelValueMap values;
	values[kRadius] = Value(3.0);
	values[kGain] = Value(0.5);
	values[kCenter] = Value(Point2D{0.25, 0.75});
	values[kInvert] = Value(true);
	values[kCount] = Value(7);
	values[kLevel] = Value(0.5);
	values[kSmall] = Value(-3);
	values[kByte] = Value(200);
	values[kMode] = Value(mode);
	values[kTaps] = Value(2);
	values[kFill] = Value(0.125);
	return values;
}

}  // namespace

namespace {

#if defined(OFXGRIP_HAS_OPENCL)
/*! A copy of a frame on the device, as a host hands one in. */
std::pair<KernelImage, opencl::OpenCLBuffer> openCLImage(opencl::OpenCLContext& context, const ImageBuffer& buffer)
{
	opencl::OpenCLBuffer memory = context.newBuffer(buffer.bytes().size(), buffer.bytes().data());
	KernelImage k;
	k.connected = true;
	k.gpu.api = GpuApi::OpenCL;
	k.gpu.queue = context.queue();
	k.gpu.handle = memory.handle();
	k.gpu.desc = buffer.desc();
	k.gpu.rowBytes = static_cast<std::ptrdiff_t>(buffer.rowBytes());
	return {k, memory};
}
#endif

/*! A backend that counts the release calls it gets. */
class CountingBackend final : public KernelBackend {
public:
	explicit CountingBackend(int& releases) : releases_(releases) {}
	GpuApi api() const noexcept override { return GpuApi::D3D12; }
	bool available() const noexcept override { return false; }
	Error dispatch(const KernelDispatch&) override { return Error::none(); }
	void releaseDeviceState() override { ++releases_; }

private:
	int& releases_;
};

}  // namespace

TEST(KernelEngine, ReleasingTheDeviceStateReachesEveryBackend)
{
	static int releases = 0;
	KernelEngine& engine = KernelEngine::shared();
	EXPECT_EQ(&KernelEngine::shared(), &engine);
	engine.registerBackend(std::make_unique<CountingBackend>(releases));
	engine.releaseDeviceState();
	EXPECT_EQ(releases, 1);
	// The CPU backend holds nothing and still renders.
	engine.releaseDeviceState();
	EXPECT_EQ(releases, 2);
	ASSERT_NE(engine.backend(GpuApi::None), nullptr);
	EXPECT_TRUE(engine.backend(GpuApi::None)->available());
}

TEST(KernelEngine, RegistersTheCpuBackendAndRefusesIncompleteDispatches)
{
	KernelEngine& engine = KernelEngine::shared();
	ASSERT_NE(engine.backend(GpuApi::None), nullptr);
	EXPECT_TRUE(engine.backend(GpuApi::None)->available());
	// A CUDA test earlier in the same process leaves its backend registered.
	const bool withoutCuda = engine.backend(GpuApi::Cuda) == nullptr;
	const std::vector<GpuApi> apis = engine.availableApis();
	EXPECT_NE(std::find(apis.begin(), apis.end(), GpuApi::None), apis.end());
	KernelDispatch empty;
	EXPECT_EQ(engine.run(empty).code(), ErrorCode::InvalidParameter);
	engine.registerBackend(nullptr);
	Prepared blur(OFXGRIP_KERNEL(GripBlur), GpuApi::None);
	ASSERT_NE(blur.implementation, nullptr);
	KernelDispatch d = blur.dispatch({});
	d.destination.gpu.api = GpuApi::Cuda;
	const Error refused = engine.run(d);
	EXPECT_FALSE(refused.ok());
	if (withoutCuda) {
		EXPECT_EQ(refused.code(), ErrorCode::MissingHostFeature);
	}
	// A Metal implementation handed to the CPU destination is refused.
	Prepared metalBlur(OFXGRIP_KERNEL(GripBlur), GpuApi::Metal);
	ASSERT_NE(metalBlur.implementation, nullptr);
	KernelDispatch wrong = metalBlur.dispatch({});
	ImageBuffer out = image({0, 0, 4, 4}, BitDepth::Float);
	wrong.destination = cpuImage(out);
	EXPECT_EQ(engine.run(wrong).code(), ErrorCode::InvalidParameter);
	// The record carries every embedded build, the Slang source, and the entry name.
	ASSERT_EQ(blur.record.implementations.size(), 4u);
	EXPECT_EQ(blur.record.implementations[0].api, GpuApi::Metal);
	EXPECT_EQ(blur.record.implementations[1].api, GpuApi::Vulkan);
	EXPECT_FALSE(blur.record.implementations[1].layoutJson.empty());
	EXPECT_EQ(blur.record.implementations[2].api, GpuApi::Cuda);
	EXPECT_FALSE(blur.record.implementations[2].layoutJson.empty());
	// The PTX comes from the CUDA 12.8 toolkit, so every driver from that release loads it.
	EXPECT_EQ(cudaToolkitVersionOf(blur.record.implementations[2].source), 12080);
	EXPECT_EQ(blur.record.implementations[3].api, GpuApi::None);
	EXPECT_EQ(blur.record.implementations[3].entryPoint, "fxGripKernel");
	EXPECT_EQ(blur.catalog.resolve("GripBlur", GpuApi::Cuda, "", ""), &blur.catalog.find("GripBlur")->implementations[2]);
	EXPECT_NE(blur.record.slangSource.find("FxGripShader"), std::string::npos);
}

TEST(KernelEngine, CpuBackendBindsValuesConstantsAndTextures)
{
	Prepared inspect(OFXGRIP_KERNEL(GripInspect), GpuApi::None);
	ASSERT_NE(inspect.implementation, nullptr);
	EXPECT_EQ(inspect.layout.form(), KernelBindingForm::Block);
	ImageBuffer first = ramp({0, 0, 8, 4}, BitDepth::Float);
	ImageBuffer second = ramp({0, 0, 8, 4}, BitDepth::UInt8);
	ImageBuffer mask = ramp({2, 1, 6, 3}, BitDepth::Half, Components::Alpha);
	ImageBuffer rampImage = ramp({0, 0, 8, 4}, BitDepth::UInt16);
	Threads threads;
	auto render = [&](int mode, const RectI& window, ImageBuffer& out, double pixelScale = 1.0) {
		KernelDispatch d = inspect.dispatch(inspectValues(mode), pixelScale);
		d.window = window;
		d.destination = cpuImage(out);
		d.sources = {cpuImage(first), cpuImage(second)};
		d.keyedImages[kRamp] = cpuImage(rampImage);
		d.keyedImages[kMask] = cpuImage(mask);
		d.threading = &threads;
		Error e = KernelEngine::shared().run(d);
		ASSERT_TRUE(e.ok()) << e.describe();
	};
	ImageBuffer out = image({0, 0, 8, 4}, BitDepth::Float);
	// Default: radius (pixelUnits × 2), gain, TAPS (constant, pixelUnits × 2), 1.
	render(0, {}, out, 2.0);
	EXPECT_FLOAT_EQ(at(out, 0, 0, 0), 6.0f);
	EXPECT_FLOAT_EQ(at(out, 7, 3, 1), 0.5f);
	EXPECT_FLOAT_EQ(at(out, 3, 2, 2), 4.0f);
	EXPECT_FLOAT_EQ(at(out, 3, 2, 3), 1.0f);
	// Mode 1: the image pixel of each texel (y up) and the pixel scale.
	render(1, {}, out, 0.5);
	EXPECT_FLOAT_EQ(at(out, 0, 0, 0), 0.5f);
	EXPECT_FLOAT_EQ(at(out, 0, 0, 1), 0.5f);
	EXPECT_FLOAT_EQ(at(out, 7, 3, 0), 7.5f);
	EXPECT_FLOAT_EQ(at(out, 7, 3, 1), 3.5f);
	EXPECT_FLOAT_EQ(at(out, 7, 3, 2), 0.5f);
	// Mode 2: texture coordinates of textures 0 and 1 (same bounds as the destination).
	render(2, {}, out);
	EXPECT_NEAR(at(out, 0, 0, 0), 0.5f / 8.0f, 1e-5f);
	EXPECT_NEAR(at(out, 0, 0, 1), 0.5f / 4.0f, 1e-5f);
	EXPECT_NEAR(at(out, 7, 3, 2), 7.5f / 8.0f, 1e-5f);
	EXPECT_NEAR(at(out, 7, 3, 3), 3.5f / 4.0f, 1e-5f);
	// Mode 3: first − second at the pixel centers: both ramps agree within 8-bit precision.
	render(3, {}, out);
	EXPECT_NEAR(at(out, 5, 2, 0), 0.0f, 0.01f);
	EXPECT_NEAR(at(out, 5, 2, 1), 0.0f, 0.01f);
	// Mode 4: center, invert, count.
	render(4, {}, out);
	EXPECT_FLOAT_EQ(at(out, 1, 1, 0), 0.25f);
	EXPECT_FLOAT_EQ(at(out, 1, 1, 1), 0.75f);
	EXPECT_FLOAT_EQ(at(out, 1, 1, 2), 1.0f);
	EXPECT_FLOAT_EQ(at(out, 1, 1, 3), 7.0f);
	// Mode 5: half, int16, uint8, and the unbound member (0).
	render(5, {}, out);
	EXPECT_FLOAT_EQ(at(out, 2, 2, 0), 0.5f);
	EXPECT_FLOAT_EQ(at(out, 2, 2, 1), -3.0f);
	EXPECT_FLOAT_EQ(at(out, 2, 2, 2), 200.0f);
	EXPECT_FLOAT_EQ(at(out, 2, 2, 3), 0.0f);
	// Mode 6: the mask (texture 3, bounds 2..6 × 1..3) sampled through its own map at a pixel
	// inside it, the ramp texel (2, 0) blue, and the texture count (5).
	render(6, {}, out);
	EXPECT_NEAR(at(out, 4, 2, 0), 0.75f, 0.01f);  // alpha image: r = a
	EXPECT_NEAR(at(out, 4, 2, 1), 0.0f, 0.01f);
	EXPECT_NEAR(at(out, 4, 2, 2), 0.25f, 0.01f);
	EXPECT_FLOAT_EQ(at(out, 4, 2, 3), 5.0f);
	// Mode 7: the first image's red sampled at its own texel center, and alpha.
	render(7, {}, out);
	EXPECT_NEAR(at(out, 4, 1, 0), 0.5f, 0.02f);
	EXPECT_FLOAT_EQ(at(out, 4, 1, 3), 1.0f);
	// Mode 8: the float constant.
	render(8, {}, out);
	EXPECT_FLOAT_EQ(at(out, 0, 3, 0), 0.125f);
	// Mode 9: the place in the full image, and the full image's size. The frame is one tile of it.
	ImageDesc part = out.desc();
	part.regionOfDefinition = {-8, 0, 24, 16};
	ImageBuffer tiled(part);
	render(9, {2, 1, 5, 3}, tiled);
	EXPECT_FLOAT_EQ(at(tiled, 2, 1, 0), 10.5f / 32.0f);
	EXPECT_FLOAT_EQ(at(tiled, 2, 1, 1), 1.5f / 16.0f);
	EXPECT_FLOAT_EQ(at(tiled, 4, 2, 2), 32.0f);
	EXPECT_FLOAT_EQ(at(tiled, 4, 2, 3), 16.0f);
	// A window renders only its pixels, into an 8-bit destination, with the mask's own bounds.
	ImageBuffer small = image({0, 0, 8, 4}, BitDepth::UInt8);
	small.view().clear();
	render(8, {2, 1, 5, 3}, small);
	EXPECT_NEAR(at(small, 2, 1, 0), 0.125f, 0.01f);
	EXPECT_FLOAT_EQ(at(small, 0, 0, 0), 0.0f);
	EXPECT_FLOAT_EQ(at(small, 5, 1, 0), 0.0f);
	// A disconnected keyed image samples transparent black; a missing positional source too.
	KernelDispatch d = inspect.dispatch(inspectValues(6));
	d.destination = cpuImage(out);
	d.sources = {cpuImage(first)};
	ASSERT_TRUE(KernelEngine::shared().run(d).ok());
	EXPECT_FLOAT_EQ(at(out, 4, 2, 0), 0.0f);
	EXPECT_FLOAT_EQ(at(out, 4, 2, 2), 0.0f);
	EXPECT_FLOAT_EQ(at(out, 4, 2, 3), 5.0f);
	// An alpha-only destination takes the texel's alpha.
	ImageBuffer alpha = image({0, 0, 8, 4}, BitDepth::Float, Components::Alpha);
	render(4, {}, alpha);
	EXPECT_FLOAT_EQ(at(alpha, 0, 0, 0), 7.0f);
	// An empty window is a no-op; abort cancels.
	KernelDispatch none = inspect.dispatch(inspectValues(0));
	none.destination = cpuImage(out);
	none.window = {0, 0, 0, 0};
	EXPECT_TRUE(KernelEngine::shared().run(none).ok());
	KernelDispatch cancelled = inspect.dispatch(inspectValues(0));
	cancelled.destination = cpuImage(out);
	cancelled.abort = []() { return true; };
	EXPECT_TRUE(KernelEngine::shared().run(cancelled).isCancellation());
}

TEST(KernelEngine, AConvertedDispatchKeepsTheFullImageBounds)
{
	Prepared inspect(OFXGRIP_KERNEL(GripInspect), GpuApi::None);
	ImageDesc desc = image({0, 0, 8, 4}, BitDepth::Float).desc();
	desc.regionOfDefinition = {0, 0, 16, 32};
	ImageBuffer out(desc);
	KernelDispatch d = inspect.dispatch(inspectValues(9));
	d.destination = cpuImage(out);
	d.window = {2, 1, 5, 3};
	EXPECT_EQ(kernelImageBounds(d), (RectI{0, 0, 16, 32}));
	ColorConversion doubled;
	doubled.matrix.m = {2, 0, 0, 0, 2, 0, 0, 0, 2};
	d.color.toHost = doubled;
	ASSERT_TRUE(KernelEngine::shared().run(d).ok());
	// The kernel wrote a scratch image over the window, then the conversion doubled the color.
	EXPECT_NEAR(at(out, 2, 1, 0), 2.0f * 2.5f / 16.0f, 1e-4f);
	EXPECT_NEAR(at(out, 2, 1, 1), 2.0f * 1.5f / 32.0f, 1e-4f);
	EXPECT_NEAR(at(out, 2, 1, 3), 32.0f, 1e-4f);
	d.imageBounds = {0, 0, 100, 50};
	EXPECT_EQ(kernelImageBounds(d), (RectI{0, 0, 100, 50}));
	desc.regionOfDefinition = {};
	ImageBuffer plain(desc);
	d.imageBounds = {};
	d.destination = cpuImage(plain);
	EXPECT_EQ(kernelImageBounds(d), (RectI{0, 0, 8, 4}));
}

TEST(KernelEngine, CpuBackendRefusesWhatItCannotRun)
{
	Prepared inspect(OFXGRIP_KERNEL(GripInspect), GpuApi::None);
	CpuKernelBackend backend;
	KernelDispatch d = inspect.dispatch(inspectValues(0));
	EXPECT_EQ(backend.dispatch(d).code(), ErrorCode::InvalidParameter);  // no destination view
	ImageBuffer out = image({0, 0, 4, 4}, BitDepth::Float);
	d.destination = cpuImage(out);
	KernelImplementation noEntry = *inspect.implementation;
	noEntry.cpuEntry = nullptr;
	d.implementation = &noEntry;
	EXPECT_EQ(backend.dispatch(d).code(), ErrorCode::InvalidParameter);
	d.implementation = inspect.implementation;
	Prepared metalInspect(OFXGRIP_KERNEL(GripInspect), GpuApi::Metal);
	d.layout = &metalInspect.layout;
	EXPECT_EQ(backend.dispatch(d).code(), ErrorCode::InvalidParameter);  // a slot layout
	d.layout = &inspect.layout;
	KernelImage gpuSource;
	gpuSource.connected = true;
	gpuSource.gpu.api = GpuApi::Metal;
	d.sources = {gpuSource};
	EXPECT_EQ(backend.dispatch(d).code(), ErrorCode::InvalidParameter);  // a GPU source
}

TEST(KernelEngine, CpuBlurMatchesAHandComputedPixel)
{
	Prepared blur(OFXGRIP_KERNEL(GripBlur), GpuApi::None);
	ASSERT_NE(blur.implementation, nullptr);
	ImageBuffer source = ramp({0, 0, 16, 2}, BitDepth::Float);
	ImageBuffer matte = ramp({0, 0, 16, 2}, BitDepth::Float);
	ImageBuffer out = image({0, 0, 16, 2}, BitDepth::Float);
	KernelValueMap values;
	values[1] = Value(0.0);  // radius 0: no spread
	values[2] = Value(1);    // TAPS
	values[3] = Value(false);
	values[11] = Value(RGB{1.0, 0.5, 1.0});
	KernelDispatch d = blur.dispatch(values);
	d.destination = cpuImage(out);
	d.sources = {cpuImage(source)};
	d.keyedImages[12] = cpuImage(matte);
	ASSERT_TRUE(KernelEngine::shared().run(d).ok());
	// r = x / 16 at the pixel center, tinted by 1, times the matte's alpha (1).
	EXPECT_NEAR(at(out, 8, 0, 0), 0.5f, 0.05f);
	EXPECT_NEAR(at(out, 8, 0, 1), 0.0f, 0.05f);  // y ramp at row 0 is ~0, tint 0.5
	EXPECT_NEAR(at(out, 8, 0, 2), 0.25f, 0.02f);
	EXPECT_FLOAT_EQ(at(out, 8, 0, 3), 1.0f);
	values[3] = Value(true);  // INVERT: rgb = a - rgb
	d = blur.dispatch(values);
	d.destination = cpuImage(out);
	d.sources = {cpuImage(source)};
	d.keyedImages[12] = cpuImage(matte);
	ASSERT_TRUE(KernelEngine::shared().run(d).ok());
	EXPECT_NEAR(at(out, 8, 0, 2), 0.75f, 0.02f);
}

#if defined(OFXGRIP_HAS_METAL)

TEST(KernelEngine, MetalBackendMatchesTheCpuBackend)
{
	std::shared_ptr<metal::MetalContext> context = metal::MetalContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No Metal device";
	}
	MetalKernelBackend::registerWithEngine();
	MetalKernelBackend::registerWithEngine();
	ASSERT_NE(KernelEngine::shared().backend(GpuApi::Metal), nullptr);
	EXPECT_TRUE(KernelEngine::shared().backend(GpuApi::Metal)->available());
	Prepared cpu(OFXGRIP_KERNEL(GripInspect), GpuApi::None);
	Prepared gpu(OFXGRIP_KERNEL(GripInspect), GpuApi::Metal);
	ASSERT_NE(gpu.implementation, nullptr);
	EXPECT_EQ(gpu.layout.form(), KernelBindingForm::Slots);
	const RectI bounds{0, 0, 24, 6};
	const RectI fullImage{-8, -2, 40, 14};
	const Transform2D placement = Transform2D::translation({2, 1}) * Transform2D::scaling({0.75, 0.5});
	for (BitDepth depth : {BitDepth::Float, BitDepth::Half, BitDepth::UInt8, BitDepth::UInt16}) {
		ImageBuffer first = ramp(bounds, depth);
		ImageBuffer second = ramp(bounds, BitDepth::Float);
		ImageBuffer mask = ramp({4, 1, 20, 5}, BitDepth::Float, Components::Alpha);
		ImageBuffer rampImage = ramp(bounds, depth);
		for (int mode : {0, 1, 2, 3, 4, 5, 6, 7, 8, 9}) {
			// CPU.
			ImageBuffer cpuOut = image(bounds, depth);
			KernelDispatch c = cpu.dispatch(inspectValues(mode), 0.5);
			c.destination = cpuImage(cpuOut);
			c.sources = {cpuImage(first), cpuImage(second)};
			c.keyedImages[kRamp] = cpuImage(rampImage);
			c.keyedImages[kMask] = cpuImage(mask);
			c.imageBounds = fullImage;
			c.placements[kMask] = placement;
			ASSERT_TRUE(KernelEngine::shared().run(c).ok());
			// Metal, over buffers the host would hand in.
			auto upload = [&](ImageBuffer& buffer) {
				metal::MetalBuffer b = context->newBuffer(buffer.bytes().size(), buffer.bytes().data());
				KernelImage k;
				k.connected = true;
				k.gpu.api = GpuApi::Metal;
				k.gpu.queue = context->queue();
				k.gpu.handle = b.handle();
				k.gpu.desc = buffer.desc();
				k.gpu.rowBytes = static_cast<std::ptrdiff_t>(buffer.rowBytes());
				return std::make_pair(k, b);
			};
			ImageBuffer gpuOut = image(bounds, depth);
			auto [outImage, outBuffer] = upload(gpuOut);
			auto [firstImage, firstBuffer] = upload(first);
			auto [secondImage, secondBuffer] = upload(second);
			auto [maskImage, maskBuffer] = upload(mask);
			auto [rampImageGpu, rampBuffer] = upload(rampImage);
			if (mode == 3) {
				firstImage.gpu.needsIntermediateCopy = true;  // Q-RESOLVE-031 path
			}
			KernelDispatch g = gpu.dispatch(inspectValues(mode), 0.5);
			g.destination = outImage;
			g.sources = {firstImage, secondImage};
			g.keyedImages[kRamp] = rampImageGpu;
			g.keyedImages[kMask] = maskImage;
			g.imageBounds = fullImage;
			g.placements[kMask] = placement;
			Error e = KernelEngine::shared().run(g);
			ASSERT_TRUE(e.ok()) << e.describe() << " mode " << mode << " depth " << toString(depth);
			ASSERT_TRUE(context->waitIdle().ok());
			std::memcpy(gpuOut.bytes().data(), outBuffer.contents(), gpuOut.bytes().size());
			for (int y = bounds.y1; y < bounds.y2; ++y) {
				for (int x = bounds.x1; x < bounds.x2; ++x) {
					for (std::size_t ch = 0; ch < 4; ++ch) {
						const float a = at(cpuOut, x, y, ch);
						const float b = at(gpuOut, x, y, ch);
						ASSERT_NEAR(a, b, depth == BitDepth::Half ? 0.01f : 0.004f) << "mode " << mode << " depth " << toString(depth) << " at " << x << "," << y << " channel " << ch;
					}
				}
			}
		}
	}
}

#endif

#if defined(OFXGRIP_HAS_OPENCL)

TEST(KernelEngine, OpenCLBackendMatchesTheCpuBackend)
{
	const std::shared_ptr<opencl::OpenCLContext> context = opencl::OpenCLContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No OpenCL device";
	}
	OpenCLKernelBackend::registerWithEngine();
	Prepared cpu(OFXGRIP_KERNEL(GripInspect), GpuApi::None);
	Prepared gpu(OFXGRIP_KERNEL(GripInspect), GpuApi::OpenCL);
	ASSERT_NE(gpu.implementation, nullptr);
	const RectI bounds{0, 0, 24, 6};
	const Transform2D placement = Transform2D::translation({2, 1}) * Transform2D::scaling({0.75, 0.5});
	for (const BitDepth depth : {BitDepth::Float, BitDepth::Half, BitDepth::UInt8, BitDepth::UInt16}) {
		for (const Components components : {Components::RGBA, Components::RGB}) {
			ImageBuffer first = ramp(bounds, depth, components);
			ImageBuffer second = ramp({-3, 0, 19, 5}, BitDepth::Float);
			ImageBuffer mask = ramp({4, 1, 20, 5}, BitDepth::Float, Components::Alpha);
			ImageBuffer rampImage = ramp(bounds, BitDepth::Float);
			for (const RectI& window : {bounds, RectI{5, 2, 17, 5}}) {
				for (int mode = 0; mode <= 9; ++mode) {
					ImageBuffer cpuOut = image(bounds, depth, components);
					KernelDispatch c = cpu.dispatch(inspectValues(mode), 0.5);
					c.destination = cpuImage(cpuOut);
					c.sources = {cpuImage(first), cpuImage(second)};
					c.keyedImages[kRamp] = cpuImage(rampImage);
					c.keyedImages[kMask] = cpuImage(mask);
					c.imageBounds = {-8, -2, 40, 14};
					c.placements[kMask] = placement;
					c.window = window;
					ASSERT_TRUE(KernelEngine::shared().run(c).ok());

					ImageBuffer gpuOut = image(bounds, depth, components);
					const auto [outImage, outBuffer] = openCLImage(*context, gpuOut);
					auto [firstImage, firstBuffer] = openCLImage(*context, first);
					const auto [secondImage, secondBuffer] = openCLImage(*context, second);
					const auto [maskImage, maskBuffer] = openCLImage(*context, mask);
					firstImage.gpu.needsIntermediateCopy = mode == 3;  // Q-RESOLVE-031 path
					KernelDispatch g = gpu.dispatch(inspectValues(mode), 0.5);
					g.destination = outImage;
					g.sources = {firstImage, secondImage};
					g.keyedImages[kRamp] = cpuImage(rampImage);  // The engine uploads it.
					g.keyedImages[kMask] = maskImage;
					g.imageBounds = c.imageBounds;
					g.placements[kMask] = placement;
					g.window = window;
					const Error e = KernelEngine::shared().run(g);
					ASSERT_TRUE(e.ok()) << e.describe() << " mode " << mode;
					ASSERT_TRUE(context->read(outBuffer.handle(), 0, gpuOut.bytes().size(), gpuOut.bytes().data()).ok());
					for (int y = bounds.y1; y < bounds.y2; ++y) {
						for (int x = bounds.x1; x < bounds.x2; ++x) {
							for (std::size_t ch = 0; ch < componentCount(components); ++ch) {
								ASSERT_NEAR(at(cpuOut, x, y, ch), at(gpuOut, x, y, ch), depth == BitDepth::Half ? 0.01f : 0.004f) << "mode " << mode << " depth " << toString(depth) << " at " << x << "," << y << " channel " << ch;
							}
						}
					}
				}
			}
		}
	}

	// A texture without an image reads transparent black.
	ImageBuffer out = image(bounds, BitDepth::Float);
	const auto [outImage, outBuffer] = openCLImage(*context, out);
	KernelDispatch g = gpu.dispatch(inspectValues(6));
	g.destination = outImage;
	ASSERT_TRUE(KernelEngine::shared().run(g).ok());
	ASSERT_TRUE(context->read(outBuffer.handle(), 0, out.bytes().size(), out.bytes().data()).ok());
	EXPECT_EQ(at(out, 5, 3, 0), 0);
	EXPECT_EQ(at(out, 5, 3, 2), 0);
	EXPECT_EQ(at(out, 5, 3, 3), 5);
}

TEST(KernelEngine, OpenCLBackendRefusesWhatItCannotRun)
{
	const std::shared_ptr<opencl::OpenCLContext> context = opencl::OpenCLContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No OpenCL device";
	}
	OpenCLKernelBackend backend;
	Prepared gpu(OFXGRIP_KERNEL(GripInspect), GpuApi::OpenCL);
	ImageBuffer out = image({0, 0, 8, 8}, BitDepth::Float);
	const auto [frame, buffer] = openCLImage(*context, out);
	KernelDispatch d = gpu.dispatch(inspectValues(0));
	EXPECT_EQ(backend.dispatch(d).code(), ErrorCode::InvalidParameter);
	d.destination = frame;
	EXPECT_TRUE(backend.dispatch(d).ok());
	d.window = {20, 20, 30, 30};
	EXPECT_TRUE(backend.dispatch(d).ok());
	d.window = {};
	d.sources = {cpuImage(out)};
	EXPECT_EQ(backend.dispatch(d).code(), ErrorCode::InvalidParameter);
	d.sources.clear();
	d.destination.gpu.queue = nullptr;
	EXPECT_EQ(backend.dispatch(d).code(), ErrorCode::MissingHostFeature);
	d.destination = frame;

	// The compiler's message names the author's line.
	KernelImplementation broken = *gpu.implementation;
	broken.source = "GRIP_KERNEL(fxGripKernel)\n{\n    nothing();\n}\n";
	d.implementation = &broken;
	d.cacheKey = "Broken";
	const Error e = backend.dispatch(d);
	EXPECT_EQ(e.code(), ErrorCode::Render);
	EXPECT_NE(e.describe().find("nothing"), std::string::npos) << e.describe();

	Prepared metal(OFXGRIP_KERNEL(GripInspect), GpuApi::Metal);
	d.layout = &metal.layout;
	EXPECT_EQ(backend.dispatch(d).code(), ErrorCode::InvalidParameter);

	KernelImage scratch;
	EXPECT_EQ(backend.makeScratch(cpuImage(out), {0, 0, 4, 4}, scratch).code(), ErrorCode::InvalidParameter);
	EXPECT_EQ(backend.makeScratch(frame, {}, scratch).code(), ErrorCode::InvalidParameter);
	ImageBuffer bytes = image({0, 0, 4, 4}, BitDepth::UInt8);
	EXPECT_EQ(backend.uploadImage(frame, bytes.view(), scratch).code(), ErrorCode::InvalidParameter);
	KernelImage lost = frame;
	lost.gpu.queue = nullptr;
	EXPECT_EQ(backend.makeScratch(lost, {0, 0, 4, 4}, scratch).code(), ErrorCode::MissingHostFeature);
	// A process that ends while the driver compiles a queued kernel can crash (pocl).
	EXPECT_TRUE(context->finish().ok());
}

#endif

TEST(KernelEngine, TheShapeFunctionsCoverTheSamePixelsOnEveryBackend)
{
#if defined(OFXGRIP_HAS_METAL)
	if (metal::MetalContext::systemDefault()) {
		MetalKernelBackend::registerWithEngine();
	}
#endif
#if defined(OFXGRIP_HAS_OPENCL)
	if (opencl::OpenCLContext::systemDefault()) {
		OpenCLKernelBackend::registerWithEngine();
	}
#endif
#if defined(OFXGRIP_HAS_VULKAN)
	if (vulkan::VulkanContext::available()) {
		VulkanKernelBackend::registerWithEngine();
	}
#endif
	// GripShapes writes the coverage of a rectangle, a circle, and an ellipse to red, green, and blue.
	const RectI bounds{-2, -1, 14, 15};
	const auto shapes = [&](GpuApi api, Point2D center, Point2D radii, ImageBuffer& out) {
		Prepared kernel(OFXGRIP_KERNEL(GripShapes), api);
		ASSERT_NE(kernel.implementation, nullptr);
		KernelDispatch d = kernel.dispatch({{1, Value(center)}, {2, Value(radii)}});
		d.accelerator = api == GpuApi::Vulkan ? api : GpuApi::None;
		d.destination = cpuImage(out);
#if defined(OFXGRIP_HAS_METAL)
		if (api == GpuApi::Metal) {
			const std::shared_ptr<metal::MetalContext> context = metal::MetalContext::systemDefault();
			const metal::MetalBuffer buffer = context->newBuffer(out.bytes().size(), out.bytes().data());
			d.destination = KernelImage{};
			d.destination.connected = true;
			d.destination.gpu.api = GpuApi::Metal;
			d.destination.gpu.queue = context->queue();
			d.destination.gpu.handle = buffer.handle();
			d.destination.gpu.desc = out.desc();
			d.destination.gpu.rowBytes = static_cast<std::ptrdiff_t>(out.rowBytes());
			const Error e = KernelEngine::shared().run(d);
			ASSERT_TRUE(e.ok()) << e.describe();
			ASSERT_TRUE(context->waitIdle().ok());
			std::memcpy(out.bytes().data(), buffer.contents(), out.bytes().size());
			return;
		}
#endif
#if defined(OFXGRIP_HAS_OPENCL)
		if (api == GpuApi::OpenCL) {
			const std::shared_ptr<opencl::OpenCLContext> context = opencl::OpenCLContext::systemDefault();
			const auto [frame, buffer] = openCLImage(*context, out);
			d.destination = frame;
			const Error e = KernelEngine::shared().run(d);
			ASSERT_TRUE(e.ok()) << e.describe();
			ASSERT_TRUE(context->read(buffer.handle(), 0, out.bytes().size(), out.bytes().data()).ok());
			return;
		}
#endif
		const Error e = KernelEngine::shared().run(d);
		ASSERT_TRUE(e.ok()) << e.describe();
	};
	const auto area = [&](const ImageBuffer& image, std::size_t channel) {
		double sum = 0;
		for (int y = bounds.y1; y < bounds.y2; ++y) {
			for (int x = bounds.x1; x < bounds.x2; ++x) {
				sum += at(image, x, y, channel);
			}
		}
		return sum;
	};

	ImageBuffer cpu = image(bounds, BitDepth::Float);
	shapes(GpuApi::None, {5.25, 6.5}, {3.5, 5}, cpu);
	// The corners are (5.25, 6.5) and (3.5, 5), in descending order.
	EXPECT_NEAR(area(cpu, 0), 1.75 * 1.5, 1e-4);
	EXPECT_NEAR(at(cpu, 3, 5, 0), 0.5, 1e-5);
	EXPECT_NEAR(at(cpu, 4, 5, 0), 1, 1e-5);
	EXPECT_NEAR(at(cpu, 5, 6, 0), 0.125, 1e-5);
	EXPECT_NEAR(area(cpu, 1), std::numbers::pi * 25, 0.5);
	EXPECT_NEAR(area(cpu, 2), std::numbers::pi * 17.5, 0.5);
	EXPECT_EQ(at(cpu, 5, 6, 1), 1);
	EXPECT_EQ(at(cpu, 5, 12, 1), 0);
	EXPECT_EQ(at(cpu, 9, 6, 2), 0);

	for (const GpuApi api : {GpuApi::Metal, GpuApi::OpenCL, GpuApi::Vulkan}) {
		const KernelBackend* backend = KernelEngine::shared().backend(api);
		if (backend == nullptr || !backend->available()) {
			continue;
		}
		ImageBuffer gpu = image(bounds, BitDepth::Float);
		shapes(api, {5.25, 6.5}, {3.5, 5}, gpu);
		for (int y = bounds.y1; y < bounds.y2; ++y) {
			for (int x = bounds.x1; x < bounds.x2; ++x) {
				for (std::size_t c = 0; c < 4; ++c) {
					ASSERT_NEAR(at(gpu, x, y, c), at(cpu, x, y, c), 1e-4) << toString(api) << " at " << x << "," << y << " channel " << c;
				}
			}
		}
	}

	ImageBuffer none = image(bounds, BitDepth::Float);
	shapes(GpuApi::None, {5.25, 6.5}, {4, 0}, none);
	EXPECT_EQ(area(none, 1), 0);
	EXPECT_EQ(area(none, 2), 0);
}

#if defined(OFXGRIP_HAS_METAL)

TEST(KernelEngine, MetalBackendRendersAWindowAndRefusesBadFrames)
{
	std::shared_ptr<metal::MetalContext> context = metal::MetalContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No Metal device";
	}
	MetalKernelBackend::registerWithEngine();
	Prepared gpu(OFXGRIP_KERNEL(GripInspect), GpuApi::Metal);
	const RectI bounds{0, 0, 10, 6};
	ImageBuffer out = image(bounds, BitDepth::Float);
	metal::MetalBuffer outBuffer = context->newBuffer(out.bytes().size());
	KernelImage destination;
	destination.connected = true;
	destination.gpu.api = GpuApi::Metal;
	destination.gpu.queue = context->queue();
	destination.gpu.handle = outBuffer.handle();
	destination.gpu.desc = out.desc();
	destination.gpu.rowBytes = static_cast<std::ptrdiff_t>(out.rowBytes());
	KernelDispatch d = gpu.dispatch(inspectValues(8));
	d.destination = destination;
	d.window = {3, 2, 7, 5};
	ASSERT_TRUE(KernelEngine::shared().run(d).ok());
	ASSERT_TRUE(context->waitIdle().ok());
	std::memcpy(out.bytes().data(), outBuffer.contents(), out.bytes().size());
	EXPECT_FLOAT_EQ(at(out, 3, 2, 0), 0.125f);
	EXPECT_FLOAT_EQ(at(out, 6, 4, 0), 0.125f);
	EXPECT_FLOAT_EQ(at(out, 2, 2, 0), 0.0f);
	EXPECT_FLOAT_EQ(at(out, 7, 2, 0), 0.0f);
	EXPECT_FLOAT_EQ(at(out, 3, 5, 0), 0.0f);
	// Unaligned rows take the blit path: a 6-byte-wide 8-bit frame with 7-byte rows.
	ImageDesc odd;
	odd.bounds = {0, 0, 1, 3};
	odd.regionOfDefinition = odd.bounds;
	odd.depth = BitDepth::UInt8;
	odd.components = Components::Alpha;
	std::vector<std::uint8_t> oddBytes(7 * 3, 0);
	metal::MetalBuffer oddBuffer = context->newBuffer(oddBytes.size(), oddBytes.data());
	KernelImage oddImage;
	oddImage.connected = true;
	oddImage.gpu.api = GpuApi::Metal;
	oddImage.gpu.queue = context->queue();
	oddImage.gpu.handle = oddBuffer.handle();
	oddImage.gpu.desc = odd;
	oddImage.gpu.rowBytes = 7;
	KernelDispatch unaligned = gpu.dispatch(inspectValues(8));
	unaligned.destination = oddImage;
	unaligned.sources = {oddImage, oddImage};
	ASSERT_TRUE(KernelEngine::shared().run(unaligned).ok());
	ASSERT_TRUE(context->waitIdle().ok());
	const auto* written = static_cast<const std::uint8_t*>(oddBuffer.contents());
	EXPECT_EQ(written[0], 32);   // 0.125 × 255 rounded
	EXPECT_EQ(written[7], 32);
	EXPECT_EQ(written[4], 0);    // the row's padding is untouched
	// Metal reads a row length that is no whole number of pixels as the next lower one, with no error.
	ImageDesc split = odd;
	split.components = Components::RGBA;
	std::vector<std::uint8_t> splitBytes(7 * 3, 0);
	metal::MetalBuffer splitBuffer = context->newBuffer(splitBytes.size(), splitBytes.data());
	KernelImage splitImage = oddImage;
	splitImage.gpu.handle = splitBuffer.handle();
	splitImage.gpu.desc = split;
	KernelDispatch splitDestination = gpu.dispatch(inspectValues(8));
	splitDestination.destination = splitImage;
	splitDestination.sources = {oddImage, oddImage};
	EXPECT_EQ(KernelEngine::shared().run(splitDestination).code(), ErrorCode::Format);
	KernelDispatch splitSource = gpu.dispatch(inspectValues(8));
	splitSource.destination = oddImage;
	splitSource.sources = {splitImage, splitImage};
	EXPECT_EQ(KernelEngine::shared().run(splitSource).code(), ErrorCode::Format);
	// An RGB frame has no Metal format; a CPU destination is refused; a CPU layout is refused.
	KernelImage rgb = destination;
	rgb.gpu.desc.components = Components::RGB;
	KernelDispatch bad = gpu.dispatch(inspectValues(0));
	bad.destination = rgb;
	EXPECT_EQ(KernelEngine::shared().run(bad).code(), ErrorCode::Format);
	MetalKernelBackend backend;
	KernelDispatch cpuDest = gpu.dispatch(inspectValues(0));
	cpuDest.destination = cpuImage(out);
	EXPECT_EQ(backend.dispatch(cpuDest).code(), ErrorCode::InvalidParameter);
	Prepared cpu(OFXGRIP_KERNEL(GripInspect), GpuApi::None);
	KernelDispatch blockLayout = gpu.dispatch(inspectValues(0));
	blockLayout.layout = &cpu.layout;
	blockLayout.destination = destination;
	EXPECT_EQ(backend.dispatch(blockLayout).code(), ErrorCode::InvalidParameter);
	KernelDispatch noQueue = gpu.dispatch(inspectValues(0));
	noQueue.destination = destination;
	noQueue.destination.gpu.queue = nullptr;
	EXPECT_EQ(backend.dispatch(noQueue).code(), ErrorCode::MissingHostFeature);
	KernelDispatch emptyWindow = gpu.dispatch(inspectValues(0));
	emptyWindow.destination = destination;
	emptyWindow.window = {20, 20, 30, 30};
	EXPECT_TRUE(backend.dispatch(emptyWindow).ok());
	KernelDispatch rgbSource = gpu.dispatch(inspectValues(0));
	rgbSource.destination = destination;
	rgbSource.sources = {rgb};
	EXPECT_EQ(backend.dispatch(rgbSource).code(), ErrorCode::Format);
}

TEST(MetalBackend, FunctionConstantsTexturesAndSamplers)
{
	std::shared_ptr<metal::MetalContext> context = metal::MetalContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No Metal device";
	}
	constexpr const char* kSource = R"MSL(
#include <metal_stdlib>
using namespace metal;
constant int SCALE [[function_constant(0)]];
constant bool FLIP [[function_constant(1)]];
kernel void scale(texture2d<float, access::sample> in [[texture(0)]], texture2d<float, access::write> out [[texture(1)]], sampler s [[sampler(0)]], uint2 gid [[thread_position_in_grid]])
{
    if (gid.x >= out.get_width() || gid.y >= out.get_height()) { return; }
    float2 uv = (float2(gid) + 0.5) / float2(out.get_width(), out.get_height());
    float4 c = in.sample(s, uv) * float(SCALE);
    out.write(FLIP ? c.bgra : c, gid);
}
)MSL";
	using namespace metal;
	MetalFunctionConstant scale;
	scale.index = 0;
	scale.type = MetalDataType::Int;
	const std::int32_t two = 2;
	std::memcpy(scale.bytes.data(), &two, sizeof two);
	MetalFunctionConstant flip;
	flip.index = 1;
	flip.type = MetalDataType::Bool;
	flip.bytes[0] = 1;
	MetalPipeline pipeline;
	Error e = context->pipeline("ofxgrip.tests.constants", kSource, "scale", {scale, flip}, pipeline);
	ASSERT_TRUE(e.ok()) << e.describe();
	MetalPipeline same;
	ASSERT_TRUE(context->pipeline("ofxgrip.tests.constants", kSource, "scale", {scale, flip}, same).ok());
	EXPECT_EQ(same.state(), pipeline.state());
	MetalPipeline other;
	flip.bytes[0] = 0;
	ASSERT_TRUE(context->pipeline("ofxgrip.tests.constants", kSource, "scale", {scale, flip}, other).ok());
	EXPECT_NE(other.state(), pipeline.state());
	// A wrong type and a missing required constant are refused.
	MetalFunctionConstant wrong = scale;
	wrong.type = MetalDataType::Float;
	EXPECT_EQ(context->pipeline("ofxgrip.tests.constants", kSource, "scale", {wrong, flip}, other).code(), ErrorCode::InvalidParameter);
	EXPECT_EQ(context->pipeline("ofxgrip.tests.constants", kSource, "scale", {scale}, other).code(), ErrorCode::InvalidParameter);

	EXPECT_EQ(metalPixelFormatFor(BitDepth::Float, Components::RGB), MetalPixelFormat::Invalid);
	EXPECT_EQ(metalPixelFormatFor(BitDepth::None, Components::RGBA), MetalPixelFormat::Invalid);
	EXPECT_EQ(metalPixelBytes(MetalPixelFormat::RGBA16Float), 8u);
	EXPECT_EQ(metalPixelBytes(MetalPixelFormat::R8Unorm), 1u);
	EXPECT_EQ(metalPixelBytes(MetalPixelFormat::Invalid), 0u);
	EXPECT_GT(context->linearTextureAlignment(MetalPixelFormat::RGBA32Float), 0u);
	EXPECT_EQ(context->linearTextureAlignment(MetalPixelFormat::Invalid), 0u);
	EXPECT_NE(context->bilinearSampler(), nullptr);
	EXPECT_EQ(context->bilinearSampler(), context->bilinearSampler());

	// A 4×2 float texture over a buffer, sampled into a private texture, and read back.
	const std::size_t rowBytes = 4 * 16;
	std::vector<float> pixels(4 * 2 * 4);
	for (std::size_t i = 0; i < pixels.size(); ++i) {
		pixels[i] = static_cast<float>(i % 4) * 0.1f;
	}
	MetalBuffer in = context->newBuffer(pixels.size() * sizeof(float), pixels.data());
	MetalTexture input;
	ASSERT_TRUE(context->textureOverBuffer(in.handle(), 0, rowBytes, 4, 2, MetalPixelFormat::RGBA32Float, false, input).ok());
	EXPECT_EQ(input.width(), 4u);
	EXPECT_EQ(input.height(), 2u);
	EXPECT_EQ(input.format(), MetalPixelFormat::RGBA32Float);
	EXPECT_NE(input.handle(), nullptr);
	MetalTexture output;
	ASSERT_TRUE(context->newTexture(4, 2, MetalPixelFormat::RGBA32Float, true, output).ok());
	MetalDispatch dispatch;
	dispatch.pipeline = pipeline;
	dispatch.width = 4;
	dispatch.height = 2;
	dispatch.textures = {{input.handle(), 0}, {output.handle(), 1}};
	dispatch.bilinearSamplers = {0};
	dispatch.threadsPerThreadgroup[0] = 8;
	dispatch.threadsPerThreadgroup[1] = 8;
	dispatch.threadsPerThreadgroup[2] = 1;
	MetalBuffer out = context->newBuffer(pixels.size() * sizeof(float));
	MetalCommandBuffer command = context->commandBuffer();
	ASSERT_TRUE(command.dispatch(dispatch).ok());
	ASSERT_TRUE(command.copyTextureToBuffer(output, out.handle(), 0, rowBytes).ok());
	command.retain(input);
	command.retain(MetalTexture{});
	ASSERT_TRUE(command.commitAndWait().ok());
	const auto* result = static_cast<const float*>(out.contents());
	// (r, g, b, a) = (0, 0.1, 0.2, 0.3) × 2, then bgra: (0.4, 0.2, 0, 0.6).
	EXPECT_NEAR(result[0], 0.4f, 1e-5f);
	EXPECT_NEAR(result[1], 0.2f, 1e-5f);
	EXPECT_NEAR(result[2], 0.0f, 1e-5f);
	EXPECT_NEAR(result[3], 0.6f, 1e-5f);
	// A blit from a buffer into a private texture and errors.
	MetalTexture scratch;
	ASSERT_TRUE(context->newTexture(4, 2, MetalPixelFormat::RGBA32Float, false, scratch).ok());
	MetalCommandBuffer second = context->commandBuffer();
	ASSERT_TRUE(second.copyBufferToTexture(in.handle(), 0, rowBytes, scratch).ok());
	EXPECT_EQ(second.copyBufferToTexture(nullptr, 0, rowBytes, scratch).code(), ErrorCode::BadHandle);
	EXPECT_EQ(second.copyBufferToTexture(in.handle(), 0, rowBytes * 8, scratch).code(), ErrorCode::BadIndex);
	EXPECT_EQ(second.copyTextureToBuffer(scratch, nullptr, 0, rowBytes).code(), ErrorCode::BadHandle);
	EXPECT_EQ(second.copyTextureToBuffer(scratch, out.handle(), 0, rowBytes * 8).code(), ErrorCode::BadIndex);
	MetalDispatch big = dispatch;
	big.threadsPerThreadgroup[0] = 4096;
	EXPECT_EQ(second.dispatch(big).code(), ErrorCode::Render);
	MetalDispatch nullTexture = dispatch;
	nullTexture.textures[0].handle = nullptr;
	EXPECT_EQ(second.dispatch(nullTexture).code(), ErrorCode::BadHandle);
	ASSERT_TRUE(second.commitAndWait().ok());
	EXPECT_EQ(second.copyBufferToTexture(in.handle(), 0, rowBytes, scratch).code(), ErrorCode::WrongPhase);
	EXPECT_EQ(second.copyTextureToBuffer(scratch, out.handle(), 0, rowBytes).code(), ErrorCode::WrongPhase);
	MetalCommandBuffer invalid;
	EXPECT_EQ(invalid.copyBufferToTexture(in.handle(), 0, rowBytes, scratch).code(), ErrorCode::BadHandle);
	EXPECT_EQ(invalid.copyTextureToBuffer(scratch, out.handle(), 0, rowBytes).code(), ErrorCode::BadHandle);
	MetalTexture none;
	EXPECT_FALSE(none.valid());
	EXPECT_EQ(none.handle(), nullptr);
	EXPECT_EQ(none.width(), 0u);
	EXPECT_EQ(none.format(), MetalPixelFormat::Invalid);
	EXPECT_EQ(context->textureOverBuffer(nullptr, 0, rowBytes, 4, 2, MetalPixelFormat::RGBA32Float, false, none).code(), ErrorCode::BadHandle);
	EXPECT_EQ(context->textureOverBuffer(in.handle(), 0, rowBytes, 0, 2, MetalPixelFormat::RGBA32Float, false, none).code(), ErrorCode::Format);
	EXPECT_EQ(context->textureOverBuffer(in.handle(), 0, 17, 4, 2, MetalPixelFormat::RGBA32Float, false, none).code(), ErrorCode::Format);
	EXPECT_EQ(context->textureOverBuffer(in.handle(), 0, rowBytes, 4, 200, MetalPixelFormat::RGBA32Float, false, none).code(), ErrorCode::BadIndex);
	EXPECT_EQ(context->newTexture(0, 0, MetalPixelFormat::RGBA32Float, false, none).code(), ErrorCode::Format);
}

#endif

#if defined(OFXGRIP_HAS_VULKAN)

TEST(KernelEngine, VulkanBackendMatchesTheCpuBackend)
{
	if (!vulkan::VulkanContext::available()) {
		GTEST_SKIP() << "No Vulkan device: " << vulkan::VulkanContext::unavailableReason();
	}
	VulkanKernelBackend::registerWithEngine();
	VulkanKernelBackend::registerWithEngine();
	ASSERT_NE(KernelEngine::shared().backend(GpuApi::Vulkan), nullptr);
	EXPECT_TRUE(KernelEngine::shared().backend(GpuApi::Vulkan)->available());
	Prepared cpu(OFXGRIP_KERNEL(GripInspect), GpuApi::None);
	Prepared gpu(OFXGRIP_KERNEL(GripInspect), GpuApi::Vulkan);
	ASSERT_NE(gpu.implementation, nullptr);
	EXPECT_EQ(gpu.layout.form(), KernelBindingForm::Descriptors);
	// A device without linear filtering of 32-bit float samples half-float sources.
	const bool halfSources = !vulkan::VulkanContext::shared()->info().float32Linear;
	const RectI bounds{0, 0, 24, 6};
	const RectI fullImage{-8, -2, 40, 14};
	const Transform2D placement = Transform2D::translation({2, 1}) * Transform2D::scaling({0.75, 0.5});
	for (BitDepth depth : {BitDepth::Float, BitDepth::Half, BitDepth::UInt8, BitDepth::UInt16}) {
		ImageBuffer first = ramp(bounds, depth);
		ImageBuffer second = ramp(bounds, BitDepth::Float);
		ImageBuffer mask = ramp({4, 1, 20, 5}, BitDepth::Float, Components::Alpha);
		ImageBuffer rampImage = ramp(bounds, depth, Components::RGB);
		for (int mode : {0, 1, 2, 3, 4, 5, 6, 7, 8, 9}) {
			auto render = [&](const Prepared& prepared, GpuApi accelerator, ImageBuffer& out) {
				KernelDispatch d = prepared.dispatch(inspectValues(mode), 0.5);
				d.destination = cpuImage(out);
				d.accelerator = accelerator;
				d.sources = {cpuImage(first), cpuImage(second)};
				d.keyedImages[kRamp] = cpuImage(rampImage);
				d.keyedImages[kMask] = cpuImage(mask);
				d.imageBounds = fullImage;
				d.placements[kMask] = placement;
				const Error e = KernelEngine::shared().run(d);
				ASSERT_TRUE(e.ok()) << e.describe() << " mode " << mode << " depth " << toString(depth);
			};
			ImageBuffer cpuOut = image(bounds, depth);
			ImageBuffer gpuOut = image(bounds, depth);
			render(cpu, GpuApi::None, cpuOut);
			render(gpu, GpuApi::Vulkan, gpuOut);
			for (int y = bounds.y1; y < bounds.y2; ++y) {
				for (int x = bounds.x1; x < bounds.x2; ++x) {
					for (std::size_t ch = 0; ch < 4; ++ch) {
						ASSERT_NEAR(at(cpuOut, x, y, ch), at(gpuOut, x, y, ch), depth == BitDepth::Half || halfSources ? 0.01f : 0.004f)
						    << "mode " << mode << " depth " << toString(depth) << " at " << x << "," << y << " channel " << ch;
					}
				}
			}
		}
	}
}

TEST(KernelEngine, VulkanBackendRendersAWindowAndRefusesBadDispatches)
{
	if (!vulkan::VulkanContext::available()) {
		GTEST_SKIP() << "No Vulkan device: " << vulkan::VulkanContext::unavailableReason();
	}
	VulkanKernelBackend::registerWithEngine();
	Prepared gpu(OFXGRIP_KERNEL(GripInspect), GpuApi::Vulkan);
	Prepared cpu(OFXGRIP_KERNEL(GripInspect), GpuApi::None);
	const RectI bounds{0, 0, 10, 6};
	// Mode 8 fills with `fill`; only the window changes, in every destination layout.
	ImageBuffer out = image(bounds, BitDepth::Float);
	KernelDispatch d = gpu.dispatch(inspectValues(8));
	d.destination = cpuImage(out);
	d.accelerator = GpuApi::Vulkan;
	d.window = {3, 2, 7, 5};
	ASSERT_TRUE(KernelEngine::shared().run(d).ok());
	EXPECT_FLOAT_EQ(at(out, 3, 2, 0), 0.125f);
	EXPECT_FLOAT_EQ(at(out, 6, 4, 0), 0.125f);
	EXPECT_FLOAT_EQ(at(out, 2, 2, 0), 0.0f);
	EXPECT_FLOAT_EQ(at(out, 7, 2, 0), 0.0f);
	EXPECT_FLOAT_EQ(at(out, 3, 5, 0), 0.0f);
	ImageBuffer alpha = image({0, 0, 3, 3}, BitDepth::UInt8, Components::Alpha);
	KernelDispatch one = gpu.dispatch(inspectValues(8));
	one.destination = cpuImage(alpha);
	one.accelerator = GpuApi::Vulkan;
	ASSERT_TRUE(KernelEngine::shared().run(one).ok());
	EXPECT_EQ(alpha.bytes()[0], 32);  // the fill's alpha, 0.125 × 255 rounded

	VulkanKernelBackend backend;
	KernelDispatch blockLayout = gpu.dispatch(inspectValues(0));
	blockLayout.layout = &cpu.layout;
	blockLayout.destination = cpuImage(out);
	EXPECT_EQ(backend.dispatch(blockLayout).code(), ErrorCode::InvalidParameter);
	KernelDispatch gpuDestination = gpu.dispatch(inspectValues(0));
	gpuDestination.destination.connected = true;
	gpuDestination.destination.gpu.api = GpuApi::Vulkan;
	EXPECT_EQ(backend.dispatch(gpuDestination).code(), ErrorCode::InvalidParameter);
	KernelDispatch noDestination = gpu.dispatch(inspectValues(0));
	EXPECT_EQ(backend.dispatch(noDestination).code(), ErrorCode::InvalidParameter);
	KernelDispatch gpuSource = gpu.dispatch(inspectValues(0));
	gpuSource.destination = cpuImage(out);
	KernelImage foreign;
	foreign.connected = true;
	foreign.gpu.api = GpuApi::Metal;
	gpuSource.sources = {foreign};
	EXPECT_EQ(backend.dispatch(gpuSource).code(), ErrorCode::InvalidParameter);
	KernelDispatch emptyWindow = gpu.dispatch(inspectValues(0));
	emptyWindow.destination = cpuImage(out);
	emptyWindow.window = {20, 20, 30, 30};
	EXPECT_TRUE(backend.dispatch(emptyWindow).ok());
	KernelDispatch aborted = gpu.dispatch(inspectValues(0));
	aborted.destination = cpuImage(out);
	aborted.abort = []() { return true; };
	EXPECT_TRUE(backend.dispatch(aborted).isCancellation());
	// The engine refuses an implementation built for another API than the accelerator's.
	KernelDispatch mismatched = cpu.dispatch(inspectValues(0));
	mismatched.destination = cpuImage(out);
	mismatched.accelerator = GpuApi::Vulkan;
	EXPECT_EQ(KernelEngine::shared().run(mismatched).code(), ErrorCode::InvalidParameter);
}

#endif

namespace {

/*! A frame in CUDA device memory, uploaded from a CPU image. A nonzero `padding` gives a pitch
    the device cannot sample in place. */
struct CudaFrame {
	const cuda::CudaDriver& driver;
	ImageDesc desc;
	std::size_t pitch{0};
	cuda::CudaDevicePointer pointer{0};

	CudaFrame(const cuda::CudaDriver& d, const ImageBuffer& source, std::size_t padding = 0) : driver(d), desc(source.desc())
	{
		pitch = desc.minimumRowBytes() + padding;
		const std::size_t height = static_cast<std::size_t>(desc.bounds.height());
		if (driver.memAlloc(&pointer, pitch * height) != cuda::kCudaSuccess) {
			pointer = 0;
			return;
		}
		cuda::CudaMemcpy2D copy;
		copy.sourceType = cuda::kCudaMemoryHost;
		copy.sourceHost = source.bytes().data();
		copy.sourcePitch = source.rowBytes();
		copy.destinationType = cuda::kCudaMemoryDevice;
		copy.destinationDevice = pointer;
		copy.destinationPitch = pitch;
		copy.widthBytes = desc.minimumRowBytes();
		copy.height = height;
		EXPECT_EQ(driver.memcpy2D(&copy), cuda::kCudaSuccess);
	}
	CudaFrame(const CudaFrame&) = delete;
	CudaFrame& operator=(const CudaFrame&) = delete;
	~CudaFrame()
	{
		if (pointer != 0) {
			driver.memFree(pointer);
		}
	}

	KernelImage image() const
	{
		KernelImage k;
		k.connected = true;
		k.gpu.api = GpuApi::Cuda;
		k.gpu.handle = reinterpret_cast<void*>(static_cast<std::uintptr_t>(pointer));
		k.gpu.desc = desc;
		k.gpu.rowBytes = static_cast<std::ptrdiff_t>(pitch);
		return k;
	}

	void download(ImageBuffer& out) const
	{
		cuda::CudaMemcpy2D copy;
		copy.sourceType = cuda::kCudaMemoryDevice;
		copy.sourceDevice = pointer;
		copy.sourcePitch = pitch;
		copy.destinationType = cuda::kCudaMemoryHost;
		copy.destinationHost = out.bytes().data();
		copy.destinationPitch = out.rowBytes();
		copy.widthBytes = desc.minimumRowBytes();
		copy.height = static_cast<std::size_t>(desc.bounds.height());
		EXPECT_EQ(driver.memcpy2D(&copy), cuda::kCudaSuccess);
	}
};

}  // namespace

// The tests below run on a real device. They skip on a machine without an NVIDIA driver, and the
// kernel tests on a driver older than the toolkit that built the fixture kernels' PTX.

TEST(KernelEngine, CudaBackendMatchesTheCpuBackendOnADevice)
{
	const cuda::CudaDriver* driver = cuda::CudaDriver::system();
	if (driver == nullptr) {
		GTEST_SKIP() << "No CUDA driver is installed";
	}
	Prepared gpu(OFXGRIP_KERNEL(GripInspect), GpuApi::Cuda);
	if (gpu.implementation == nullptr) {
		GTEST_SKIP() << "GripInspect has no PTX build";
	}
	ofxgrip::testing::CudaDeviceContext context;
	if (!context.current()) {
		GTEST_SKIP() << context.unavailableReason();
	}
	Prepared cpu(OFXGRIP_KERNEL(GripInspect), GpuApi::None);
	EXPECT_EQ(gpu.layout.form(), KernelBindingForm::Block);
	CudaKernelBackend backend(driver);
	ASSERT_TRUE(backend.available());
	if (!backend.accepts(*gpu.implementation)) {
		GTEST_SKIP() << "The driver (CUDA " << driver->version() << ") is older than the toolkit that built the PTX (CUDA " << cudaToolkitVersionOf(gpu.implementation->source) << ")";
	}
	const RectI bounds{0, 0, 24, 6};
	const RectI fullImage{-8, -2, 40, 14};
	const Transform2D placement = Transform2D::translation({2, 1}) * Transform2D::scaling({0.75, 0.5});
	for (BitDepth depth : {BitDepth::Float, BitDepth::Half, BitDepth::UInt8, BitDepth::UInt16}) {
		ImageBuffer first = ramp(bounds, depth);
		ImageBuffer second = ramp(bounds, BitDepth::Float);
		ImageBuffer mask = ramp({4, 1, 20, 5}, BitDepth::Float, Components::Alpha);
		ImageBuffer rampImage = ramp(bounds, depth);
		CudaFrame firstFrame(*driver, first);
		CudaFrame secondFrame(*driver, second, 12);
		CudaFrame maskFrame(*driver, mask);
		CudaFrame rampFrame(*driver, rampImage);
		ASSERT_NE(firstFrame.pointer, 0u);
		ASSERT_NE(secondFrame.pointer, 0u);
		ASSERT_NE(maskFrame.pointer, 0u);
		ASSERT_NE(rampFrame.pointer, 0u);
		for (int mode : {0, 1, 2, 3, 4, 5, 6, 7, 8, 9}) {
			ImageBuffer cpuOut = image(bounds, BitDepth::Float);
			KernelDispatch onCpu = cpu.dispatch(inspectValues(mode), 0.5);
			onCpu.destination = cpuImage(cpuOut);
			onCpu.imageBounds = fullImage;
			onCpu.placements[kMask] = placement;
			onCpu.sources = {cpuImage(first), cpuImage(second)};
			onCpu.keyedImages[kRamp] = cpuImage(rampImage);
			onCpu.keyedImages[kMask] = cpuImage(mask);
			Error e = KernelEngine::shared().run(onCpu);
			ASSERT_TRUE(e.ok()) << e.describe() << " mode " << mode << " depth " << toString(depth);

			ImageBuffer gpuOut = image(bounds, BitDepth::Float);
			CudaFrame outFrame(*driver, gpuOut);
			ASSERT_NE(outFrame.pointer, 0u);
			KernelDispatch onGpu = gpu.dispatch(inspectValues(mode), 0.5);
			onGpu.destination = outFrame.image();
			onGpu.imageBounds = fullImage;
			onGpu.placements[kMask] = placement;
			onGpu.sources = {firstFrame.image(), secondFrame.image()};
			onGpu.keyedImages[kRamp] = rampFrame.image();
			onGpu.keyedImages[kMask] = maskFrame.image();
			e = backend.dispatch(onGpu);
			ASSERT_TRUE(e.ok()) << e.describe() << " mode " << mode << " depth " << toString(depth);
			outFrame.download(gpuOut);
			for (int y = bounds.y1; y < bounds.y2; ++y) {
				for (int x = bounds.x1; x < bounds.x2; ++x) {
					for (std::size_t ch = 0; ch < 4; ++ch) {
						ASSERT_NEAR(at(cpuOut, x, y, ch), at(gpuOut, x, y, ch), depth == BitDepth::Half ? 0.01f : 0.004f)
						    << "mode " << mode << " depth " << toString(depth) << " at " << x << "," << y << " channel " << ch;
					}
				}
			}
		}
	}
	EXPECT_EQ(backend.cachedModuleCount(), 1u);
	backend.releaseDeviceState();
	EXPECT_EQ(backend.cachedModuleCount(), 0u);
}

TEST(KernelEngine, CudaShapeFunctionsMatchTheCpuOnADevice)
{
	const cuda::CudaDriver* driver = cuda::CudaDriver::system();
	if (driver == nullptr) {
		GTEST_SKIP() << "No CUDA driver is installed";
	}
	Prepared gpu(OFXGRIP_KERNEL(GripShapes), GpuApi::Cuda);
	if (gpu.implementation == nullptr) {
		GTEST_SKIP() << "GripShapes has no PTX build";
	}
	ofxgrip::testing::CudaDeviceContext context;
	if (!context.current()) {
		GTEST_SKIP() << context.unavailableReason();
	}
	CudaKernelBackend backend(driver);
	ASSERT_TRUE(backend.available());
	if (!backend.accepts(*gpu.implementation)) {
		GTEST_SKIP() << "The driver (CUDA " << driver->version() << ") is older than the toolkit that built the PTX (CUDA " << cudaToolkitVersionOf(gpu.implementation->source) << ")";
	}
	Prepared cpu(OFXGRIP_KERNEL(GripShapes), GpuApi::None);
	const RectI bounds{-2, -1, 14, 15};
	for (const Point2D radii : {Point2D{3.5, 5}, Point2D{4, 0}}) {
		const KernelValueMap values{{1, Value(Point2D{5.25, 6.5})}, {2, Value(radii)}};
		ImageBuffer cpuOut = image(bounds, BitDepth::Float);
		KernelDispatch onCpu = cpu.dispatch(values);
		onCpu.destination = cpuImage(cpuOut);
		Error e = KernelEngine::shared().run(onCpu);
		ASSERT_TRUE(e.ok()) << e.describe();

		ImageBuffer gpuOut = image(bounds, BitDepth::Float);
		CudaFrame outFrame(*driver, gpuOut);
		ASSERT_NE(outFrame.pointer, 0u);
		KernelDispatch onGpu = gpu.dispatch(values);
		onGpu.destination = outFrame.image();
		e = backend.dispatch(onGpu);
		ASSERT_TRUE(e.ok()) << e.describe();
		outFrame.download(gpuOut);
		for (int y = bounds.y1; y < bounds.y2; ++y) {
			for (int x = bounds.x1; x < bounds.x2; ++x) {
				for (std::size_t ch = 0; ch < 4; ++ch) {
					ASSERT_NEAR(at(gpuOut, x, y, ch), at(cpuOut, x, y, ch), 1e-4) << "radii " << radii.x << "," << radii.y << " at " << x << "," << y << " channel " << ch;
				}
			}
		}
	}
	backend.releaseDeviceState();
}

TEST(KernelEngine, CudaBackendRendersAWindowAndABlurOnADevice)
{
	const cuda::CudaDriver* driver = cuda::CudaDriver::system();
	if (driver == nullptr) {
		GTEST_SKIP() << "No CUDA driver is installed";
	}
	Prepared inspect(OFXGRIP_KERNEL(GripInspect), GpuApi::Cuda);
	Prepared gpuBlur(OFXGRIP_KERNEL(GripBlur), GpuApi::Cuda);
	if (inspect.implementation == nullptr || gpuBlur.implementation == nullptr) {
		GTEST_SKIP() << "The fixture kernels have no PTX build";
	}
	ofxgrip::testing::CudaDeviceContext context;
	if (!context.current()) {
		GTEST_SKIP() << context.unavailableReason();
	}
	CudaKernelBackend backend(driver);
	if (!backend.accepts(*inspect.implementation) || !backend.accepts(*gpuBlur.implementation)) {
		GTEST_SKIP() << "The driver (CUDA " << driver->version() << ") is older than the toolkit that built the PTX (CUDA " << cudaToolkitVersionOf(inspect.implementation->source) << ")";
	}

	// Mode 8 fills with `fill`; only the window changes.
	const RectI bounds{0, 0, 10, 6};
	ImageBuffer out = image(bounds, BitDepth::Float);
	{
		CudaFrame outFrame(*driver, out);
		ASSERT_NE(outFrame.pointer, 0u);
		KernelDispatch d = inspect.dispatch(inspectValues(8));
		d.destination = outFrame.image();
		d.window = {3, 2, 7, 5};
		const Error e = backend.dispatch(d);
		ASSERT_TRUE(e.ok()) << e.describe();
		outFrame.download(out);
	}
	EXPECT_FLOAT_EQ(at(out, 3, 2, 0), 0.125f);
	EXPECT_FLOAT_EQ(at(out, 6, 4, 0), 0.125f);
	EXPECT_FLOAT_EQ(at(out, 2, 2, 0), 0.0f);
	EXPECT_FLOAT_EQ(at(out, 7, 2, 0), 0.0f);
	EXPECT_FLOAT_EQ(at(out, 3, 5, 0), 0.0f);

	// The blur, with a spread and both settings of its specialization constant.
	Prepared cpuBlur(OFXGRIP_KERNEL(GripBlur), GpuApi::None);
	const RectI frame{0, 0, 16, 8};
	ImageBuffer source = ramp(frame, BitDepth::Float);
	ImageBuffer matte = ramp(frame, BitDepth::Float);
	CudaFrame sourceFrame(*driver, source);
	CudaFrame matteFrame(*driver, matte);
	ASSERT_NE(sourceFrame.pointer, 0u);
	ASSERT_NE(matteFrame.pointer, 0u);
	for (bool invert : {false, true}) {
		KernelValueMap values;
		values[1] = Value(2.0);
		values[2] = Value(3);
		values[3] = Value(invert);
		values[11] = Value(RGB{1.0, 0.5, 1.0});
		ImageBuffer cpuOut = image(frame, BitDepth::Float);
		KernelDispatch onCpu = cpuBlur.dispatch(values);
		onCpu.destination = cpuImage(cpuOut);
		onCpu.sources = {cpuImage(source)};
		onCpu.keyedImages[12] = cpuImage(matte);
		Error e = KernelEngine::shared().run(onCpu);
		ASSERT_TRUE(e.ok()) << e.describe();
		ImageBuffer gpuOut = image(frame, BitDepth::Float);
		CudaFrame outFrame(*driver, gpuOut);
		ASSERT_NE(outFrame.pointer, 0u);
		KernelDispatch onGpu = gpuBlur.dispatch(values);
		onGpu.destination = outFrame.image();
		onGpu.sources = {sourceFrame.image()};
		onGpu.keyedImages[12] = matteFrame.image();
		e = backend.dispatch(onGpu);
		ASSERT_TRUE(e.ok()) << e.describe();
		outFrame.download(gpuOut);
		for (int y = frame.y1; y < frame.y2; ++y) {
			for (int x = frame.x1; x < frame.x2; ++x) {
				for (std::size_t ch = 0; ch < 4; ++ch) {
					ASSERT_NEAR(at(cpuOut, x, y, ch), at(gpuOut, x, y, ch), 0.004f) << "invert " << invert << " at " << x << "," << y << " channel " << ch;
				}
			}
		}
	}
	backend.releaseDeviceState();
}

TEST(KernelEngine, SoftenOnCudaMatchesTheCpuOnADevice)
{
	const cuda::CudaDriver* driver = cuda::CudaDriver::system();
	if (driver == nullptr) {
		GTEST_SKIP() << "No CUDA driver is installed";
	}
	Prepared gpu(OFXGRIP_KERNEL(Soften), GpuApi::Cuda);
	if (gpu.implementation == nullptr) {
		GTEST_SKIP() << "Soften has no PTX build";
	}
	ofxgrip::testing::CudaDeviceContext context;
	if (!context.current()) {
		GTEST_SKIP() << context.unavailableReason();
	}
	CudaKernelBackend backend(driver);
	if (!backend.accepts(*gpu.implementation)) {
		GTEST_SKIP() << "The driver is older than the toolkit that built the PTX";
	}
	Prepared cpu(OFXGRIP_KERNEL(Soften), GpuApi::None);
	struct Case {
		double radius;
		double edge;
		double curve;
		bool matte;
		Point2D pixelScale;
	};
	const Case cases[] = {{0, 0.2, 1, false, {1, 1}}, {6, 0.2, 1, false, {1, 1}}, {6, 0.2, 1, true, {1, 1}}, {17.5, 0, 2.5, true, {1, 1}}, {60, 1, 0.5, false, {1, 1}}, {12, 0.2, 1, true, {1, 0.5}}};
	const RectI frame{0, 0, 48, 32};
	const RectI grown{-10, -10, 58, 42};
	for (BitDepth depth : {BitDepth::Float, BitDepth::Half, BitDepth::UInt8, BitDepth::UInt16}) {
		// The alpha runs from 0 to 1 along a row, so a part of the frame is clear.
		ImageBuffer source = ramp(frame, depth);
		ImageBuffer matte = ramp(frame, BitDepth::Float);
		for (int y = frame.y1; y < frame.y2; ++y) {
			for (int x = frame.x1; x < frame.x2; ++x) {
				writeComponent(source.view().pixel(x, y), depth, 2, static_cast<float>((x * 7 + y * 5) % 16) / 15.0f);
				writeComponent(source.view().pixel(x, y), depth, 3, x < 8 ? 0.0f : static_cast<float>(x - 7) / 40.0f);
				writeComponent(matte.view().pixel(x, y), BitDepth::Float, 3, static_cast<float>(y) / 31.0f);
			}
		}
		CudaFrame sourceFrame(*driver, source);
		CudaFrame matteFrame(*driver, matte, 12);
		ASSERT_NE(sourceFrame.pointer, 0u);
		ASSERT_NE(matteFrame.pointer, 0u);
		for (const Case& c : cases) {
			SCOPED_TRACE(std::string(toString(depth)) + " radius " + std::to_string(c.radius) + (c.matte ? " with a matte" : ""));
			KernelValueMap values;
			values[1] = Value(c.radius);
			values[2] = Value(c.edge);
			values[3] = Value(c.curve);
			values[4] = Value(c.matte);
			ImageBuffer cpuOut = image(grown, BitDepth::Float);
			KernelDispatch onCpu = cpu.dispatch(values);
			onCpu.pixelScale = c.pixelScale;
			onCpu.destination = cpuImage(cpuOut);
			onCpu.sources = {cpuImage(source), cpuImage(matte)};
			Error e = KernelEngine::shared().run(onCpu);
			ASSERT_TRUE(e.ok()) << e.describe();

			// The card renders the frame in four tiles.
			ImageBuffer gpuOut = image(grown, BitDepth::Float);
			CudaFrame outFrame(*driver, gpuOut);
			ASSERT_NE(outFrame.pointer, 0u);
			for (const RectI& window : {RectI{-10, -10, 21, 13}, RectI{21, -10, 58, 13}, RectI{-10, 13, 21, 42}, RectI{21, 13, 58, 42}}) {
				KernelDispatch onGpu = gpu.dispatch(values);
				onGpu.pixelScale = c.pixelScale;
				onGpu.window = window;
				onGpu.imageBounds = grown;
				onGpu.destination = outFrame.image();
				onGpu.sources = {sourceFrame.image(), matteFrame.image()};
				e = backend.dispatch(onGpu);
				ASSERT_TRUE(e.ok()) << e.describe();
			}
			outFrame.download(gpuOut);
			int lit = 0;
			for (int y = grown.y1; y < grown.y2; ++y) {
				for (int x = grown.x1; x < grown.x2; ++x) {
					lit += at(cpuOut, x, y, 3) > 0 ? 1 : 0;
					for (std::size_t ch = 0; ch < 4; ++ch) {
						ASSERT_NEAR(at(cpuOut, x, y, ch), at(gpuOut, x, y, ch), depth == BitDepth::Half ? 0.01f : 0.004f) << "at " << x << "," << y << " channel " << ch;
					}
				}
			}
			EXPECT_GT(lit, 1000);
		}
	}
	backend.releaseDeviceState();
}

TEST(KernelEngine, CudaUploadsAGradientRampOnADevice)
{
	const cuda::CudaDriver* driver = cuda::CudaDriver::system();
	if (driver == nullptr) {
		GTEST_SKIP() << "No CUDA driver is installed";
	}
	Prepared gpu(OFXGRIP_KERNEL(GripInspect), GpuApi::Cuda);
	if (gpu.implementation == nullptr) {
		GTEST_SKIP() << "GripInspect has no PTX build";
	}
	ofxgrip::testing::CudaDeviceContext context;
	if (!context.current()) {
		GTEST_SKIP() << context.unavailableReason();
	}
	CudaKernelBackend::registerWithEngine();
	CudaKernelBackend& backend = *static_cast<CudaKernelBackend*>(KernelEngine::shared().backend(GpuApi::Cuda));
	if (!backend.accepts(*gpu.implementation)) {
		GTEST_SKIP() << "The driver (CUDA " << driver->version() << ") is older than the toolkit that built the PTX (CUDA " << cudaToolkitVersionOf(gpu.implementation->source) << ")";
	}
	const GradientData gradient({GradientStop{0, RGBA{1, 0, 0, 1}, 0.5}, GradientStop{1, RGBA{0, 0, 1, 0.5}, 0.5}});
	ImageBuffer rampImage = gradientImage(gradient, 16);
	const RectI rampBounds = rampImage.desc().bounds;
	ASSERT_EQ(rampBounds, (RectI{0, 0, 16, 1}));

	// The upload copies bottom-up and top-down views byte for byte.
	const RectI bounds{0, 0, 24, 6};
	ImageBuffer frame = image(bounds, BitDepth::Float);
	CudaFrame likeFrame(*driver, frame);
	ASSERT_NE(likeFrame.pointer, 0u);
	ImageBuffer block = ramp({0, 0, 16, 5}, BitDepth::Float);
	const std::size_t rowLength = block.desc().minimumRowBytes();
	const int rows = block.desc().bounds.height();
	std::vector<std::uint8_t> flipped(rowLength * static_cast<std::size_t>(rows));
	for (int y = 0; y < rows; ++y) {
		std::memcpy(flipped.data() + static_cast<std::size_t>(rows - 1 - y) * rowLength, block.view().pixel(0, y), rowLength);
	}
	ImageView topDown;
	topDown.desc = block.desc();
	topDown.data = flipped.data() + static_cast<std::size_t>(rows - 1) * rowLength;
	topDown.rowBytes = -static_cast<std::ptrdiff_t>(rowLength);
	for (const ImageView& view : {rampImage.view(), block.view(), topDown}) {
		KernelImage uploaded;
		const Error e = backend.uploadImage(likeFrame.image(), view, uploaded);
		ASSERT_TRUE(e.ok()) << e.describe();
		ASSERT_TRUE(uploaded.isGpu());
		EXPECT_EQ(uploaded.bounds(), view.desc.bounds);
		ASSERT_EQ(driver->streamSynchronize(nullptr), cuda::kCudaSuccess);
		const std::size_t length = view.desc.minimumRowBytes();
		std::vector<std::uint8_t> back(length * static_cast<std::size_t>(view.desc.bounds.height()));
		cuda::CudaMemcpy2D copy;
		copy.sourceType = cuda::kCudaMemoryDevice;
		copy.sourceDevice = static_cast<cuda::CudaDevicePointer>(reinterpret_cast<std::uintptr_t>(uploaded.gpu.handle));
		copy.sourcePitch = static_cast<std::size_t>(uploaded.gpu.rowBytes);
		copy.destinationType = cuda::kCudaMemoryHost;
		copy.destinationHost = back.data();
		copy.destinationPitch = length;
		copy.widthBytes = length;
		copy.height = static_cast<std::size_t>(view.desc.bounds.height());
		ASSERT_EQ(driver->memcpy2D(&copy), cuda::kCudaSuccess);
		for (int y = view.desc.bounds.y1; y < view.desc.bounds.y2; ++y) {
			EXPECT_EQ(std::memcmp(back.data() + static_cast<std::size_t>(y - view.desc.bounds.y1) * length, view.pixel(view.desc.bounds.x1, y), length), 0) << "row " << y;
		}
	}

	// Mode 6 writes the ramp's texel (2, 0) blue into every pixel. The engine uploads the CPU ramp
	// for the CUDA frame, and the result matches the CPU backend's.
	ImageBuffer mask = ramp({4, 1, 20, 5}, BitDepth::Float, Components::Alpha);
	CudaFrame maskFrame(*driver, mask);
	ASSERT_NE(maskFrame.pointer, 0u);
	Prepared cpu(OFXGRIP_KERNEL(GripInspect), GpuApi::None);
	ImageBuffer cpuOut = image(bounds, BitDepth::Float);
	KernelDispatch onCpu = cpu.dispatch(inspectValues(6));
	onCpu.destination = cpuImage(cpuOut);
	onCpu.keyedImages[kRamp] = cpuImage(rampImage);
	onCpu.keyedImages[kMask] = cpuImage(mask);
	Error e = KernelEngine::shared().run(onCpu);
	ASSERT_TRUE(e.ok()) << e.describe();

	ImageBuffer gpuOut = image(bounds, BitDepth::Float);
	CudaFrame outFrame(*driver, gpuOut);
	ASSERT_NE(outFrame.pointer, 0u);
	KernelDispatch onGpu = gpu.dispatch(inspectValues(6));
	onGpu.destination = outFrame.image();
	onGpu.keyedImages[kRamp] = cpuImage(rampImage);
	onGpu.keyedImages[kMask] = maskFrame.image();
	e = KernelEngine::shared().run(onGpu);
	ASSERT_TRUE(e.ok()) << e.describe();
	ASSERT_EQ(driver->streamSynchronize(nullptr), cuda::kCudaSuccess);
	outFrame.download(gpuOut);
	const float rampBlue = at(rampImage, 2, 0, 2);
	EXPECT_GT(rampBlue, 0.0f);
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		for (int x = bounds.x1; x < bounds.x2; ++x) {
			ASSERT_FLOAT_EQ(at(gpuOut, x, y, 2), rampBlue) << "at " << x << "," << y;
			for (std::size_t ch = 0; ch < 4; ++ch) {
				ASSERT_NEAR(at(cpuOut, x, y, ch), at(gpuOut, x, y, ch), 0.004f) << "at " << x << "," << y << " channel " << ch;
			}
		}
	}
	backend.releaseDeviceState();
}

TEST(KernelEngine, CudaWatermarkMatchesTheCpuCompositeOnADevice)
{
	const cuda::CudaDriver* driver = cuda::CudaDriver::system();
	if (driver == nullptr) {
		GTEST_SKIP() << "No CUDA driver is installed";
	}
	ofxgrip::testing::CudaDeviceContext context;
	if (!context.current()) {
		GTEST_SKIP() << context.unavailableReason();
	}
	WatermarkConfiguration configuration = WatermarkConfiguration::unlicensed("I");
	configuration.angleDegrees = 0;
	configuration.fontSize = 216;
	configuration.color = {1, 0, 0, 1};
	configuration.opacity = 1.0;
	const Watermark mark(configuration);
	const RectI bounds{0, 0, 70, 70};
	const RectI window{10, 20, 60, 50};
	for (BitDepth depth : {BitDepth::Float, BitDepth::Half, BitDepth::UInt8, BitDepth::UInt16}) {
		ImageBuffer expected = ramp(bounds, depth);
		ImageBuffer actual = image(bounds, depth);
		CudaFrame device(*driver, expected, 12);
		ASSERT_NE(device.pointer, 0u);
		mark.composite(expected.view(), window, {70, 70});
		const Error e = cuda::cudaWatermark(device.image().gpu, window, {70, 70}, {}, mark, driver);
		ASSERT_TRUE(e.ok()) << e.describe();
		device.download(actual);
		const ImageView a = expected.view();
		const ImageView b = actual.view();
		for (int y = bounds.y1; y < bounds.y2; ++y) {
			ASSERT_EQ(std::memcmp(a.pixel(0, y), b.pixel(0, y), expected.desc().minimumRowBytes()), 0) << toString(depth) << " row " << y;
		}
	}
}

TEST(KernelEngine, CudaLiveImageMatchesTheCpuSnapshotOnADevice)
{
	const cuda::CudaDriver* driver = cuda::CudaDriver::system();
	if (driver == nullptr) {
		GTEST_SKIP() << "No CUDA driver is installed";
	}
	ofxgrip::testing::CudaDeviceContext context;
	if (!context.current()) {
		GTEST_SKIP() << context.unavailableReason();
	}
	const auto feed = std::make_shared<LiveImageFeed>(2);
	const auto strip = std::make_shared<LiveImageView>(feed);
	strip->movedToWindow(true);
	// The first frame keeps its size, and the second is scaled down.
	for (const RectI& bounds : {RectI{-3, 4, 97, 64}, RectI{0, 0, 960, 540}}) {
		for (BitDepth depth : {BitDepth::Float, BitDepth::Half, BitDepth::UInt8, BitDepth::UInt16}) {
			for (Components components : {Components::RGBA, Components::RGB, Components::Alpha}) {
				SCOPED_TRACE(::testing::Message() << bounds.width() << " wide, " << toString(depth) << ", " << toString(components));
				ImageBuffer source = ramp(bounds, depth, components);
				CudaFrame device(*driver, source, 48);
				ASSERT_NE(device.pointer, 0u);
				feed->clear();
				ASSERT_TRUE(feed->publish(0, source.view()));
				const Error e = cuda::cudaLiveImage(*feed, 1, device.image().gpu, driver);
				ASSERT_TRUE(e.ok()) << e.describe();
				const auto expected = feed->frame(0);
				const auto actual = feed->frame(1);
				ASSERT_NE(expected, nullptr);
				ASSERT_NE(actual, nullptr);
				EXPECT_EQ(actual->source, source.desc());
				EXPECT_EQ(actual->pixels.desc(), expected->pixels.desc());
				EXPECT_TRUE(actual->pixels.bytes() == expected->pixels.bytes());
			}
		}
	}
	strip->movedToWindow(false);
}
