// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// What a render draws with: kernels with images of their own, and the stages without a kernel.
#include "Rig.hpp"

#include <ofxgrip/adapters/aegrip/FrameStage.hpp>

#include "../../src/adapters/aegrip/features/PremultipliedFrame.hpp"

OFXGRIP_DECLARE_KERNEL(GripCurves);
OFXGRIP_DECLARE_KERNEL(GripTrail);

namespace {

using namespace ofxgrip::aegrip;
using ofxgrip::testing::flat;
using ofxgrip::testing::onEveryApi;
using ofxgrip::testing::Pixel;
using sample::expectPixel;
using sample::kHigh;
using sample::kWide;
using sample::places;
namespace mini = ofxgrip::minihost;

constexpr LayerRequest kMatte{2};
constexpr RectI kWhole{0, 0, kWide, kHigh};

/*! An effect with a second layer whose kernel is made in `setup`. */
class Drawn final : public Effect {
public:
	std::function<std::unique_ptr<FrameKernel>()> make;
	std::function<Error(PreRender&)> pre;
	std::function<Error(const RenderFrame&, const FrameKernel*)> work;
	LayerParam matte;

	void setup(EffectDescriptor& descriptor) override
	{
		descriptor.name = "Drawn";
		descriptor.matchName = "com.example.drawn";
		descriptor.category = "Samples";
		descriptor.rendersOnGpu = true;
		descriptor.expandsOutput = true;
		if (make) {
			kernel_ = make();
		}
	}
	void declareParams(ParamDeclarations& params) override { matte = params.layer(9, "Matte"); }
	Error preRender(PreRender& render) const override
	{
		if (pre) {
			return pre(render);
		}
		render.request(kInput, render.info().layerRect());
		render.request(kMatte, matte, render.info().layerRect());
		render.setResult(render.requested(), render.info().layerRect());
		return Error::none();
	}
	Error render(const RenderFrame& frame) const override { return work(frame, kernel_.get()); }

private:
	std::unique_ptr<FrameKernel> kernel_;
};

std::unique_ptr<sample::EffectRig> rigOf(std::function<Error(const RenderFrame&, const FrameKernel*)> work, std::function<std::unique_ptr<FrameKernel>()> make = {}, std::function<Error(PreRender&)> pre = {})
{
	auto rig = std::make_unique<sample::EffectRig>(
		[=] {
			auto effect = std::make_unique<Drawn>();
			effect->work = work;
			effect->make = make;
			effect->pre = pre;
			return effect;
		},
		ofxgrip::testing::gpuHost());
	rig->open({}, kOfxImageEffectContextGeneral);
	rig->instance->setInput("Source", places());
	return rig;
}

/*! Renders on the CPU and on every GPU of the machine. */
void onDevices(sample::EffectRig& rig, const std::function<void(const mini::RenderResult&)>& check)
{
	int apis = 0;
	onEveryApi(*rig.instance, [&](const mini::RenderResult& result) {
		++apis;
		check(result);
	});
#if defined(__APPLE__)
	EXPECT_GE(apis, 2) << "the CPU and Metal";
#else
	EXPECT_GE(apis, 1);
#endif
}

std::shared_ptr<const ImageBuffer> picture(int side, Pixel color)
{
	return flat(color, ofxgrip::Components::RGBA, {0, 0, side, side});
}

/*! The color of `places`. */
Pixel placeAt(int x, int y)
{
	return {static_cast<float>(x) / 128, static_cast<float>(y) / 128, 0.125f, 0.5f};
}

Pixel mixed(Pixel a, const Pixel& b, float amount)
{
	for (std::size_t c = 0; c < a.size(); ++c) {
		a[c] += (b[c] - a[c]) * amount;
	}
	return a;
}

}  // namespace

TEST(AegripDrawing, APremultipliedKernelGetsItsLayersPicturesAndPlaces)
{
	const Pixel other{0.1f, 0.2f, 0, 0.25f};
	const std::shared_ptr<const ImageBuffer> red = picture(6, {1, 0, 0, 1});
	const std::shared_ptr<const ImageBuffer> green = picture(4, {0, 1, 0, 1});
	const auto size = std::make_shared<double>(1);
	const auto rig = rigOf(
		[=](const RenderFrame& frame, const FrameKernel* kernel) {
			KernelRun given;
			given.inputs = {{"mix", 0.25}, {"center", Point2D{40, 8}}, {"radius", 5.0}, {"boost", 1.0}, {"INVERT", false}};
			given.layers = {{"previous", kMatte}};
			given.pictures = {{"stamp", red}, {"ramp", green}};
			given.placements = {{.key = "stamp", .center = {20, 10}, .scale = *size}};
			return kernel->run(frame, given);
		},
		[] { return std::make_unique<FrameKernel>(OFXGRIP_KERNEL(GripTrail), KernelAlpha::Premultiplied); });
	rig->instance->setInput("p9", flat(other, ofxgrip::Components::RGBA, kWhole));
	onDevices(*rig, [&](const mini::RenderResult& result) {
		expectPixel(result, 50, 5, mixed(placeAt(50, 5), other, 0.25f), 1e-4f);
		expectPixel(result, 40, 23, {0, 1, 0, 1}, 1e-4f);
		expectPixel(result, 20, 21, {1, 0, 0, 1}, 1e-4f);
		expectPixel(result, 20, 10, mixed(placeAt(20, 10), other, 0.25f), 1e-4f);
		expectPixel(result, 24, 21, mixed(placeAt(24, 21), other, 0.25f), 1e-4f);
	});
	*size = 0;
	onDevices(*rig, [&](const mini::RenderResult& result) { expectPixel(result, 20, 21, mixed(placeAt(20, 21), other, 0.25f), 1e-4f); });
}

TEST(AegripDrawing, ALayerShowsAtItsPlaceAndSize)
{
	const auto rig = rigOf(
		[](const RenderFrame& frame, const FrameKernel* kernel) {
			KernelRun given;
			given.inputs = {{"mix", 0.0}, {"center", Point2D{-50, -50}}, {"radius", 1.0}, {"boost", 1.0}, {"INVERT", false}};
			given.sources.clear();
			given.layers = {{"stamp", kMatte}};
			given.placements = {{.key = "stamp", .center = {20, 10}, .scale = 0.5}};
			return kernel->run(frame, given);
		},
		[] { return std::make_unique<FrameKernel>(OFXGRIP_KERNEL(GripTrail), KernelAlpha::Premultiplied); });
	rig->instance->setInput("p9", flat({1, 0, 0, 1}, ofxgrip::Components::RGBA, kWhole));
	// The layer is 32 by 16 there, and its middle is 22 rows above the lower edge.
	onDevices(*rig, [](const mini::RenderResult& result) {
		expectPixel(result, 5, 15, {1, 0, 0, 1}, 1e-4f);
		expectPixel(result, 34, 28, {1, 0, 0, 1}, 1e-4f);
		expectPixel(result, 38, 22, {0, 0, 0, 0}, 1e-4f);
		expectPixel(result, 20, 11, {0, 0, 0, 0}, 1e-4f);
	});
}

TEST(AegripDrawing, AStraightKernelReadsTheColorWithoutItsAlpha)
{
	const auto rig = rigOf(
		[](const RenderFrame& frame, const FrameKernel* kernel) {
			return kernel->run(frame, {{"mix", 0.0}, {"center", Point2D{-50, -50}}, {"radius", 1.0}, {"boost", 1.0}, {"INVERT", true}});
		},
		[] { return std::make_unique<FrameKernel>(OFXGRIP_KERNEL(GripTrail)); });
	rig->instance->setInput("Source", flat({0.1f, 0.2f, 0.05f, 0.5f}, ofxgrip::Components::RGBA, kWhole));
	// The kernel turns the straight color 0.2, 0.4, 0.1 into 0.3, 0.1, 0.4.
	onDevices(*rig, [](const mini::RenderResult& result) { expectPixel(result, 30, 15, {0.15f, 0.05f, 0.2f, 0.5f}, 1e-4f); });
}

TEST(AegripDrawing, EachCurveOfASetHasItsOwnRow)
{
	const std::vector<CurveChannel> channels{{"tone", "Tone", CurveRole::Remap, CurveDomain::Linear}, {"hue", "Hue", CurveRole::Shift, CurveDomain::Circular}};
	const auto curves = std::make_shared<const ImageBuffer>(curveSetImage(CurveSet{}, channels));
	const auto rig = rigOf(
		[curves](const RenderFrame& frame, const FrameKernel* kernel) {
			KernelRun given;
			given.pictures = {{"curves", curves}};
			return kernel->run(frame, given);
		},
		[] { return std::make_unique<FrameKernel>(OFXGRIP_KERNEL(GripCurves)); });
	rig->instance->setInput("Source", flat({0, 0, 0.75f, 1}, ofxgrip::Components::RGBA, kWhole));
	onDevices(*rig, [](const mini::RenderResult& result) { expectPixel(result, 30, 15, {0.25f, 0.5f, 0.75f, 1}, 1e-4f); });
}

TEST(AegripDrawing, AKernelThatIsNamedAWrongPictureFailsTheRender)
{
	const auto rig = rigOf(
		[](const RenderFrame& frame, const FrameKernel* kernel) {
			KernelRun given;
			given.pictures = {{"nothing", picture(2, {1, 1, 1, 1})}};
			return kernel->run(frame, given);
		},
		[] { return std::make_unique<FrameKernel>(OFXGRIP_KERNEL(GripCurves)); });
	EXPECT_FALSE(rig->instance->render({}).ok());
}

TEST(AegripDrawing, ADissolveBlendsByAlphaWithoutAKernel)
{
	const Pixel other{0.1f, 0.2f, 0, 0.25f};
	const auto amount = std::make_shared<double>(0);
	const auto rig = rigOf([amount](const RenderFrame& frame, const FrameKernel*) { return drawDissolve(frame, Effect::kInput, kMatte, *amount); });
	rig->instance->setInput("p9", flat(other, ofxgrip::Components::RGBA, kWhole));
	for (const float at : {0.0f, 0.25f, 1.0f}) {
		*amount = at;
		onDevices(*rig, [&](const mini::RenderResult& result) { expectPixel(result, 50, 5, mixed(placeAt(50, 5), other, at), 1e-4f); });
	}
	rig->instance->disconnect("p9");
	*amount = 0.25;
	onDevices(*rig, [](const mini::RenderResult& result) { expectPixel(result, 50, 5, mixed(placeAt(50, 5), {}, 0.25f), 1e-4f); });
}

TEST(AegripDrawing, ALayerIsDrawnThroughItsMatrix)
{
	// Mirrors the rows about the middle, then moves the layer 10 to the left and 7 rows down.
	const Transform2D matrix = Transform2D::translation({-10, 7}) * Transform2D::scaling({1, -1}).about({0, kHigh / 2.0});
	const auto rig = rigOf([matrix](const RenderFrame& frame, const FrameKernel*) { return drawTransformed(frame, Effect::kInput, matrix, ResampleFilter::Bilinear); }, {},
	                       [matrix](PreRender& pre) { return requestTransformed(pre, Effect::kInput, matrix, ResampleFilter::Bilinear); });
	onDevices(*rig, [](const mini::RenderResult& result) {
		// The layer's row 20 from the bottom is row 20 from the top after the mirror, and row 27 after the move.
		expectPixel(result, 30, kHigh - 1 - 27, placeAt(40, 20), 1e-4f);
		expectPixel(result, 60, 10, {0, 0, 0, 0}, 1e-4f);
	});
	RectD region;
	ASSERT_EQ(rig->instance->regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
	// The bilinear filter spreads the edge by one pixel.
	EXPECT_EQ(region, (RectD{-11, -8, 55, 26}));
}

TEST(AegripDrawing, AMovedEdgeWeighsItsColorsByAlphaOnce)
{
	constexpr int kEdge = 32;
	const auto edge = [](Pixel left, Pixel right, ofxgrip::Premultiplication premultiplication) {
		return ofxgrip::testing::paint([=](int x, int) { return x < kEdge ? left : right; }, ofxgrip::Components::RGBA, kWhole, premultiplication);
	};
	const Transform2D half = Transform2D::translation({0.5, 0});
	const auto rig = rigOf(
		[half](const RenderFrame& frame, const FrameKernel*) {
			// A stage multiplies an image that does not say it is premultiplied.
			ofxgrip::KernelImage made;
			EXPECT_TRUE(premultipliedImage(frame, frame.kernelImage(Effect::kInput), made).ok());
			EXPECT_EQ(made.cpu.desc.premultiplication, ofxgrip::Premultiplication::Premultiplied);
			EXPECT_EQ(made.gpu.desc.premultiplication, ofxgrip::Premultiplication::Premultiplied);
			return drawTransformed(frame, Effect::kInput, half, ResampleFilter::Bilinear);
		},
		{}, [half](PreRender& pre) { return requestTransformed(pre, Effect::kInput, half, ResampleFilter::Bilinear); });
	rig->instance->setInput("Source", edge({0.2f, 0, 0, 0.25f}, {0, 0.8f, 0, 1}, ofxgrip::Premultiplication::Premultiplied));
	onDevices(*rig, [](const mini::RenderResult& result) { expectPixel(result, kEdge, 15, {0.1f, 0.4f, 0, 0.625f}, 1e-4f); });
	// The same picture from a host with straight color.
	rig->instance->setInput("Source", edge({0.8f, 0, 0, 0.25f}, {0, 0.8f, 0, 1}, ofxgrip::Premultiplication::Unpremultiplied));
	onDevices(*rig, [](const mini::RenderResult& result) {
		const bool straight = result.image.desc().premultiplication == ofxgrip::Premultiplication::Unpremultiplied;
		const float scale = straight ? 1 / 0.625f : 1;
		expectPixel(result, kEdge, 15, {0.1f * scale, 0.4f * scale, 0, 0.625f}, 1e-4f);
	});
}

TEST(AegripDrawing, AMatrixWithoutAnInverseShowsNothing)
{
	const auto rig = rigOf([](const RenderFrame& frame, const FrameKernel*) { return drawTransformed(frame, Effect::kInput, Transform2D::scaling({0, 1})); });
	onDevices(*rig, [](const mini::RenderResult& result) { expectPixel(result, 30, 15, {0, 0, 0, 0}); });
}

TEST(AegripDrawing, AMatrixMovesTheRectangleOfTheLayer)
{
	EXPECT_EQ(transformedRect({0, 0, 10, 10}, Transform2D::scaling({2, 0.25})), (PixelRect{0, 0, 20, 3}));
	EXPECT_TRUE(transformedRect({}, Transform2D::scaling({2, 2})).empty());
	EXPECT_TRUE(transformedRect({0, 0, 10, 10}, Transform2D::scaling({0, 1})).empty());
}

TEST(AegripDrawing, AFrameDrawsAMarkAndBindsADispatch)
{
	const auto rig = rigOf([](const RenderFrame& frame, const FrameKernel*) {
		KernelDispatch dispatch;
		frame.bind(dispatch, {Effect::kInput, kMatte});
		EXPECT_EQ(dispatch.sources.size(), 2u);
		EXPECT_FALSE(dispatch.sources[1].connected);
		EXPECT_EQ(dispatch.imageBounds, kWhole);
		EXPECT_EQ(dispatch.window, frame.grid().toPixels(frame.area()));
		EXPECT_EQ(dispatch.destination.bounds(), frame.output().forKernel().bounds());
		if (Error error = frame.copy(Effect::kInput)) {
			return error;
		}
		WatermarkConfiguration mark = WatermarkConfiguration::unlicensed("IIIIIIII");
		mark.fontSize = 900;
		mark.angleDegrees = 0;
		return frame.draw(Watermark(mark));
	});
	onDevices(*rig, [](const mini::RenderResult& result) {
		int changed = 0;
		for (int x = 0; x < kWide; ++x) {
			changed += std::abs(readComponent(result.image.view().pixel(x, kHigh / 2), result.image.desc().depth, 2) - 0.125f) > 1e-3f ? 1 : 0;
		}
		EXPECT_GT(changed, 0);
	});
}
