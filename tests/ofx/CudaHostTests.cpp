// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The CUDA frames of the mini host against a fake driver, whose device memory is on the host. The
// tests prove what the host hands to an effect, and what it frees. `SpotBundle` and `Soften` render
// real kernels on an NVIDIA card.
#include "PixelRig.hpp"

#include <ofxgrip/minihost/CudaDevice.hpp>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace ofxgrip;
using namespace ofxgrip::cuda;
using namespace ofxgrip::minihost;
using ofxgrip::testing::EffectRig;
using ofxgrip::testing::expectPixel;
using ofxgrip::testing::gpuHost;
using ofxgrip::testing::paint;
using ofxgrip::testing::Pixel;

namespace {

constexpr CudaResult kFailure = 2;
int contextTag = 0;
int streamTag = 0;
int lateStreamTag = 0;
thread_local void* currentContext = nullptr;

struct FakeCard {
	std::mutex mutex;
	std::set<void*> memory;
	std::vector<void*> waits;  // the stream of each wait
	std::vector<CudaMemcpy2D> late;  // the copies on the late streams
	int contexts{0};
	int streams{0};
	std::string failOn;
	int failAfter{0};  // the call of that name that fails, counted from 0

	/*! Whether a call goes on. All but the two that find a context need it current. */
	CudaResult enter(const std::string& name, bool needsContext = true)
	{
		std::lock_guard<std::mutex> lock(mutex);
		if (needsContext) {
			EXPECT_EQ(currentContext, &contextTag) << name;
		}
		return name == failOn && failAfter-- <= 0 ? kFailure : kCudaSuccess;
	}
};

FakeCard* card = nullptr;

template <typename... Arguments>
CudaResult unused(Arguments...)
{
	ADD_FAILURE() << "The host called a function it has no use for";
	return kFailure;
}

const CudaDriver& fakeDriver()
{
	static const CudaDriver driver = [] {
		CudaDriver d;
		d.init = unused;
		d.ctxGetCurrent = [](void** context) -> CudaResult {
			*context = currentContext;
			return kCudaSuccess;
		};
		d.ctxGetDevice = unused;
		d.ctxSynchronize = unused;
		d.deviceGetAttribute = unused;
		d.getErrorName = unused;
		d.moduleLoadData = unused;
		d.moduleUnload = unused;
		d.moduleGetFunction = unused;
		d.moduleGetGlobal = unused;
		d.memAlloc = [](CudaDevicePointer* pointer, std::size_t bytes) -> CudaResult {
			if (const CudaResult r = card->enter("memAlloc")) {
				return r;
			}
			void* memory = std::malloc(bytes);
			std::lock_guard<std::mutex> lock(card->mutex);
			card->memory.insert(memory);
			*pointer = reinterpret_cast<std::uintptr_t>(memory);
			return kCudaSuccess;
		};
		d.memFree = [](CudaDevicePointer pointer) -> CudaResult {
			card->enter("memFree");
			void* memory = reinterpret_cast<void*>(static_cast<std::uintptr_t>(pointer));
			std::lock_guard<std::mutex> lock(card->mutex);
			EXPECT_EQ(card->memory.erase(memory), 1u);
			std::free(memory);
			return kCudaSuccess;
		};
		d.memcpyHtoD = [](CudaDevicePointer to, const void* from, std::size_t bytes) -> CudaResult {
			if (const CudaResult r = card->enter("memcpyHtoD")) {
				return r;
			}
			std::memcpy(reinterpret_cast<void*>(static_cast<std::uintptr_t>(to)), from, bytes);
			return kCudaSuccess;
		};
		d.memcpyHtoDAsync = [](CudaDevicePointer to, const void* from, std::size_t bytes, void*) -> CudaResult {
			if (const CudaResult r = card->enter("memcpyHtoDAsync")) {
				return r;
			}
			std::memcpy(reinterpret_cast<void*>(static_cast<std::uintptr_t>(to)), from, bytes);
			return kCudaSuccess;
		};
		d.memcpy2D = [](const CudaMemcpy2D* copy) -> CudaResult {
			if (const CudaResult r = card->enter("memcpy2D")) {
				return r;
			}
			EXPECT_EQ(copy->sourceType, kCudaMemoryDevice);
			EXPECT_EQ(copy->destinationType, kCudaMemoryHost);
			for (std::size_t row = 0; row < copy->height; ++row) {
				std::memcpy(static_cast<std::uint8_t*>(copy->destinationHost) + row * copy->destinationPitch, reinterpret_cast<const std::uint8_t*>(static_cast<std::uintptr_t>(copy->sourceDevice)) + row * copy->sourcePitch, copy->widthBytes);
			}
			return kCudaSuccess;
		};
		d.memcpy2DAsync = [](const CudaMemcpy2D* copy, void* stream) -> CudaResult {
			const CudaResult r = card->enter("memcpy2DAsync");
			EXPECT_EQ(stream, &lateStreamTag);
			std::lock_guard<std::mutex> lock(card->mutex);
			if (r == kCudaSuccess) {
				card->late.push_back(*copy);
			}
			return r;
		};
		d.arrayCreate = unused;
		d.arrayDestroy = unused;
		d.texObjectCreate = unused;
		d.texObjectDestroy = unused;
		d.surfObjectCreate = unused;
		d.surfObjectDestroy = unused;
		d.launchKernel = unused;
		d.streamSynchronize = [](void* stream) -> CudaResult {
			const CudaResult r = card->enter("streamSynchronize");
			std::lock_guard<std::mutex> lock(card->mutex);
			if (stream != &lateStreamTag) {
				card->waits.push_back(stream);
				return r;
			}
			for (const CudaMemcpy2D& copy : card->late) {
				void* to = reinterpret_cast<void*>(static_cast<std::uintptr_t>(copy.destinationDevice));
				void* from = reinterpret_cast<void*>(static_cast<std::uintptr_t>(copy.sourceDevice));
				EXPECT_EQ(card->memory.count(to) + card->memory.count(from), 2u) << "both ends outlive the copy";
				std::memcpy(to, from, copy.widthBytes);
			}
			card->late.clear();
			return kCudaSuccess;
		};
		return d;
	}();
	return driver;
}

CudaHostFunctions fakeFunctions()
{
	CudaHostFunctions f;
	f.driver = &fakeDriver();
	f.deviceGet = [](int* device, int ordinal) -> CudaResult {
		*device = 7 + ordinal;
		return card->enter("deviceGet", false);
	};
	f.primaryContextRetain = [](void** context, int device) -> CudaResult {
		EXPECT_EQ(device, 7);
		if (const CudaResult r = card->enter("primaryContextRetain", false)) {
			return r;
		}
		++card->contexts;
		*context = &contextTag;
		return kCudaSuccess;
	};
	f.primaryContextRelease = [](int device) -> CudaResult {
		EXPECT_EQ(device, 7);
		--card->contexts;
		return kCudaSuccess;
	};
	f.contextSetCurrent = [](void* context) -> CudaResult {
		if (const CudaResult r = context != nullptr ? card->enter("contextSetCurrent", false) : kCudaSuccess) {
			return r;
		}
		currentContext = context;
		return kCudaSuccess;
	};
	f.streamCreate = [](void** stream, unsigned flags) -> CudaResult {
		if (const CudaResult r = card->enter("streamCreate")) {
			return r;
		}
		++card->streams;
		*stream = flags == 0 ? &streamTag : &lateStreamTag;
		return kCudaSuccess;
	};
	f.streamDestroy = [](void* stream) -> CudaResult {
		EXPECT_TRUE(stream == &streamTag || stream == &lateStreamTag);
		--card->streams;
		return card->enter("streamDestroy");
	};
	f.launchHostFunction = [](void* stream, void (*function)(void*), void*) -> CudaResult {
		EXPECT_EQ(stream, &lateStreamTag);
		EXPECT_NE(function, nullptr);
		return card->enter("launchHostFunction");
	};
	return f;
}

/*! Halves the source. It writes a CUDA frame through its handle. */
class Halve final : public ImageEffect {
public:
	static inline bool onCuda = true;
	static inline bool takesStream = true;
	static inline std::atomic<int> cudaRenders{0};
	static inline std::atomic<int> sequences{0};

	void describe(EffectDescriptor& effect) override
	{
		effect.label = "Halve";
		effect.contexts = {EffectKind::Filter};
		effect.cudaRender = onCuda;
		effect.cudaStream = takesStream;
	}
	void describeInContext(ContextDescriptor&) override {}
	Error sequenceBegan(const SequenceRenderArgs& args) override { return sequence(args); }
	Error sequenceEnded(const SequenceRenderArgs& args) override { return sequence(args); }
	Error render(RenderFrame& frame) override
	{
		const InputImage* source = frame.source();
		if (source == nullptr) {
			return Error::make(ErrorCode::Render, "No source");
		}
		ImageView from = source->view;
		ImageView to = frame.output;
		if (frame.outputIsGpu()) {
			++cudaRenders;
			EXPECT_EQ(frame.outputGpu.api, GpuApi::Cuda);
			EXPECT_EQ(source->gpu.api, GpuApi::Cuda);
			EXPECT_EQ(currentContext, &contextTag);
			EXPECT_EQ(frame.outputGpu.queue, takesStream ? &streamTag : nullptr);
			from = viewOf(source->gpu);
			to = viewOf(frame.outputGpu);
		}
		const RectI window = frame.args.renderWindow;
		for (int y = window.y1; y < window.y2; ++y) {
			for (int x = window.x1; x < window.x2; ++x) {
				for (std::size_t c = 0; c < componentCount(to.desc.components); ++c) {
					writeComponent(to.pixel(x, y), to.desc.depth, c, readComponent(from.pixel(x, y), from.desc.depth, c) / 2);
				}
			}
		}
		return Error::none();
	}

private:
	static Error sequence(const SequenceRenderArgs& args)
	{
		if (args.gpu == GpuApi::Cuda) {
			++sequences;
			EXPECT_EQ(args.gpuQueue, takesStream ? &streamTag : nullptr);
			EXPECT_EQ(currentContext, &contextTag);
		}
		return Error::none();
	}
	static ImageView viewOf(const GpuImage& image)
	{
		std::lock_guard<std::mutex> lock(card->mutex);
		EXPECT_EQ(card->memory.count(image.handle), 1u) << "the frame is in device memory";
		ImageView view;
		view.desc = image.desc;
		view.data = static_cast<std::uint8_t*>(image.handle);
		view.rowBytes = image.rowBytes;
		return view;
	}
};

Pixel ramp(int x, int y)
{
	return {static_cast<float>(x) / 16, static_cast<float>(y) / 8, 0.5f, 1};
}

class CudaHost : public ::testing::Test {
protected:
	void SetUp() override
	{
		card = &card_;
		currentContext = nullptr;
		Halve::onCuda = Halve::takesStream = true;
		Halve::cudaRenders = Halve::sequences = 0;
		request_.gpu = GpuApi::Cuda;
	}
	void TearDown() override
	{
		rig_.reset();
		EXPECT_EQ(card_.memory.size(), 0u);
		EXPECT_EQ(card_.contexts, 0);
		EXPECT_EQ(card_.streams, 0);
		EXPECT_EQ(currentContext, nullptr);
		card = nullptr;
	}
	/*! Opens an instance on a host with the fake device. */
	Instance& start(HostOptions options = gpuHost())
	{
		// A new rig clears the registry, so the earlier one goes first.
		rig_.reset();
		Error error;
		options.cudaDevice = CudaDevice::open(fakeFunctions(), error);
		EXPECT_TRUE(error.ok()) << error.describe();
		rig_ = std::make_unique<EffectRig<Halve>>(std::move(options));
		Instance& instance = rig_->open(kOfxImageEffectContextFilter);
		instance.setInput(kOfxImageEffectSimpleSourceClipName, paint(ramp));
		return instance;
	}
	static void expectHalved(const RenderResult& result)
	{
		for (const auto& [x, y] : {std::pair{0, 0}, std::pair{3, 5}, std::pair{11, 2}}) {
			const Pixel full = ramp(x, y);
			expectPixel(result, x, y, {full[0] / 2, full[1] / 2, full[2] / 2, full[3] / 2});
		}
	}
	FakeCard card_;
	RenderRequest request_;
	std::unique_ptr<EffectRig<Halve>> rig_;
};

}  // namespace

TEST_F(CudaHost, HandsOutDeviceMemoryAndTheStreamOnEveryThread)
{
	Instance& instance = start();
	expectHalved(instance.render(request_));
	EXPECT_EQ(Halve::cudaRenders, 1);
	EXPECT_EQ(Halve::sequences, 2) << "the begin and the end";
	request_.tileSize = 4;
	request_.threads = 3;
	const RenderResult tiled = instance.render(request_);
	EXPECT_EQ(tiled.gpu, GpuApi::Cuda);
	EXPECT_EQ(tiled.tileCount, 6);
	expectHalved(tiled);
	EXPECT_EQ(Halve::cudaRenders, 7);
	EXPECT_EQ(card_.waits, (std::vector<void*>{&streamTag, &streamTag}));
	EXPECT_EQ(card_.memory.size(), 0u) << "the frames of a render are freed with it";
}

TEST_F(CudaHost, AnEffectThatTakesNoStreamGetsNone)
{
	Halve::takesStream = false;
	const RenderResult result = start().render(request_);
	EXPECT_EQ(result.gpu, GpuApi::Cuda);
	expectHalved(result);
	EXPECT_EQ(card_.waits, std::vector<void*>{nullptr}) << "the default stream";
}

TEST_F(CudaHost, HandsOutFramesOfEveryDepth)
{
	Instance& instance = start();
	for (const BitDepth depth : {BitDepth::Half, BitDepth::UInt8, BitDepth::UInt16}) {
		SCOPED_TRACE(std::string(toString(depth)));
		request_.depth = depth;
		const RenderResult result = instance.render(request_);
		ASSERT_TRUE(result.ok());
		EXPECT_EQ(result.gpu, GpuApi::Cuda);
		EXPECT_EQ(result.image.desc().depth, depth);
		EXPECT_NEAR(readComponent(result.image.view().pixel(8, 4), depth, 0), 0.25f, 0.003f);
		EXPECT_NEAR(readComponent(result.image.view().pixel(8, 4), depth, 2), 0.25f, 0.003f);
	}
}

TEST_F(CudaHost, FallsBackToTheCpu)
{
	const auto onCpu = [&](Instance& instance, const RenderRequest& request) {
		const RenderResult result = instance.render(request);
		ASSERT_TRUE(result.ok());
		EXPECT_EQ(result.gpu, GpuApi::None);
		EXPECT_EQ(Halve::cudaRenders, 0);
	};
	{
		SCOPED_TRACE("a frame of one channel");
		RenderRequest alpha = request_;
		alpha.components = Components::Alpha;
		onCpu(start(), alpha);
	}
	{
		SCOPED_TRACE("a host without CUDA");
		HostOptions options = gpuHost();
		options.cudaRenderSupported = false;
		onCpu(start(options), request_);
	}
	{
		SCOPED_TRACE("an effect without CUDA");
		Halve::onCuda = false;
		onCpu(start(), request_);
	}
}

TEST_F(CudaHost, AFailedCallFailsTheRenderAndFreesTheFrames)
{
	Instance& instance = start();
	// The first allocation and copy are the output's, the second the source's.
	const std::pair<const char*, int> calls[] = {{"contextSetCurrent", 0}, {"memAlloc", 0}, {"memAlloc", 1}, {"memcpyHtoD", 0}, {"memcpyHtoD", 1}, {"streamSynchronize", 0}, {"memcpy2D", 0}};
	for (const auto& [name, after] : calls) {
		SCOPED_TRACE(std::string(name) + " " + std::to_string(after));
		card_.failOn = name;
		card_.failAfter = after;
		const RenderResult result = instance.render(request_);
		EXPECT_EQ(result.status, kOfxStatFailed);
		EXPECT_EQ(result.gpu, GpuApi::Cuda);
		EXPECT_EQ(card_.memory.size(), 0u);
		EXPECT_EQ(currentContext, nullptr);
	}
	card_.failOn.clear();
	expectHalved(instance.render(request_));
}

// The fake card is no driver OfxGrip knows, so nothing waits for it, and the effect reads the
// frame as the host left it. `CudaDevice.ARenderWaitsForALateSource` is the wait on a real one.
TEST_F(CudaHost, LateInputsAreEmptyUntilTheHostsCopyIsDone)
{
	HostOptions options = gpuHost();
	options.cudaLateInputs = true;
	Instance& instance = start(options);
	expectHalved(instance.render(request_));
	EXPECT_TRUE(card_.late.empty()) << "a host that gives a stream orders its copies on it";
	Halve::takesStream = false;
	Instance& streamless = start(options);
	const RenderResult result = streamless.render(request_);
	ASSERT_TRUE(result.ok());
	expectPixel(result, 3, 5, {0, 0, 0, 0});
	EXPECT_TRUE(card_.late.empty());
	EXPECT_EQ(card_.memory.size(), 0u);
	EXPECT_EQ(card_.streams, 1) << "the device's own";
	// The frames are the output's, the bytes on the way, and the input's.
	const std::pair<const char*, int> calls[] = {{"memAlloc", 1}, {"memAlloc", 2}, {"memcpyHtoD", 2}, {"streamCreate", 0}, {"launchHostFunction", 0}, {"memcpy2DAsync", 0}};
	for (const auto& [name, after] : calls) {
		SCOPED_TRACE(std::string(name) + " " + std::to_string(after));
		card_.failOn = name;
		card_.failAfter = after;
		EXPECT_EQ(streamless.render(request_).status, kOfxStatFailed);
		EXPECT_EQ(card_.memory.size(), 0u);
		EXPECT_EQ(card_.streams, 1);
	}
	card_.failOn.clear();
}

TEST_F(CudaHost, ADeviceThatDoesNotOpenSaysWhy)
{
	for (const char* name : {"deviceGet", "primaryContextRetain", "contextSetCurrent", "streamCreate"}) {
		SCOPED_TRACE(name);
		card_.failOn = name;
		card_.failAfter = 0;
		Error error;
		EXPECT_EQ(CudaDevice::open(fakeFunctions(), error), nullptr);
		EXPECT_EQ(error.code(), ErrorCode::HostCall);
		EXPECT_EQ(card_.contexts, 0);
	}
	Error error;
	EXPECT_EQ(CudaDevice::open(CudaHostFunctions{}, error), nullptr);
	EXPECT_EQ(error.code(), ErrorCode::MissingHostFeature);
}

TEST_F(CudaHost, TheEarlierContextComesBack)
{
	Instance& instance = start();
	int other = 0;
	currentContext = &other;
	EXPECT_TRUE(instance.render(request_).ok());
	EXPECT_EQ(currentContext, &other);
	currentContext = nullptr;
}

// The machine's own device, where there is one.
TEST(CudaDevice, TheMachinesDeviceKeepsWhatItIsGiven)
{
	const std::shared_ptr<CudaDevice> device = CudaDevice::systemDefault();
	EXPECT_EQ(device, CudaDevice::systemDefault());
	if (!device) {
		EXPECT_FALSE(CudaHostFunctions::system().complete());
		GTEST_SKIP() << "No CUDA device";
	}
	const CudaDevice::Current current(device.get());
	ASSERT_TRUE(current.ok());
	const std::vector<float> values{0.25f, -1, 3e6f, 0};
	const std::size_t bytes = values.size() * sizeof(float);
	CudaDevice::Buffer buffer;
	ASSERT_TRUE(device->upload(values.data(), bytes, buffer).ok());
	std::vector<float> back(values.size());
	ASSERT_TRUE(device->finish(device->stream()).ok());
	ASSERT_TRUE(device->read(buffer, back.data(), bytes).ok());
	EXPECT_EQ(back, values);
}

namespace {

/*! Reads its source, and the frame before it, as the driver finds them, and writes nothing. */
class ReadsBack final : public ImageEffect {
public:
	static inline std::vector<float> now;
	static inline std::vector<float> before;

	void describe(EffectDescriptor& effect) override
	{
		effect.label = "Reads Back";
		effect.contexts = {EffectKind::Filter};
		effect.cudaRender = true;
		effect.temporalAccess = true;
	}
	void describeInContext(ContextDescriptor&) override {}
	Error render(RenderFrame& frame) override
	{
		now = pixels(frame.source());
		before = pixels(frame.inputAt(kOfxImageEffectSimpleSourceClipName, frame.args.time - 1));
		return Error::none();
	}

private:
	static std::vector<float> pixels(const InputImage* image)
	{
		if (image == nullptr || image->gpu.api != GpuApi::Cuda) {
			return {};
		}
		const auto row = static_cast<std::size_t>(image->gpu.rowBytes);
		const auto height = static_cast<std::size_t>(image->gpu.desc.bounds.height());
		std::vector<float> out(row * height / sizeof(float));
		CudaMemcpy2D copy;
		copy.sourceType = kCudaMemoryDevice;
		copy.sourceDevice = reinterpret_cast<std::uintptr_t>(image->gpu.handle);
		copy.destinationType = kCudaMemoryHost;
		copy.destinationHost = out.data();
		copy.sourcePitch = copy.destinationPitch = copy.widthBytes = row;
		copy.height = height;
		EXPECT_EQ(CudaDriver::system()->memcpy2D(&copy), kCudaSuccess);
		return out;
	}
};

std::vector<float> floats(const ImageBuffer& image)
{
	std::vector<float> out(image.bytes().size() / sizeof(float));
	std::memcpy(out.data(), image.bytes().data(), out.size() * sizeof(float));
	return out;
}

}  // namespace

// Q-RESOLVE-058 on the machine's own card: the host's copy into the source is still pending, on a
// stream that the default stream does not wait for.
TEST(CudaDevice, ARenderWaitsForALateSource)
{
	if (!CudaDevice::systemDefault()) {
		GTEST_SKIP() << "No CUDA device";
	}
	HostOptions options = gpuHost();
	options.cudaLateInputs = true;
	EffectRig<ReadsBack> rig(options);
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	const auto source = paint(ramp);
	const auto earlier = paint([](int x, int y) { return ramp(y, x); });
	instance.setInput(kOfxImageEffectSimpleSourceClipName, source);
	RenderRequest request;
	request.gpu = GpuApi::Cuda;
	request.time = 5;
	// The upload of a second frame waits for the first, so the source is late only on its own.
	RenderResult result = instance.render(request);
	ASSERT_TRUE(result.ok());
	ASSERT_EQ(result.gpu, GpuApi::Cuda);
	EXPECT_EQ(ReadsBack::now, floats(*source));
	instance.setInputAt(kOfxImageEffectSimpleSourceClipName, 4, earlier);
	result = instance.render(request);
	ASSERT_TRUE(result.ok());
	ASSERT_EQ(result.gpu, GpuApi::Cuda);
	EXPECT_EQ(ReadsBack::before, floats(*earlier));
}
