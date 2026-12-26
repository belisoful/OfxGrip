// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Nuke and Natron modules and the multi-plane archetype, in the mini host's Nuke and Natron and
// in a host with neither's extensions.
#include <ofxgrip/ofx/archetypes/MultiPlaneEffect.hpp>
#include <ofxgrip/ofx/archetypes/TransformEffect.hpp>
#include <ofxgrip/ofx/components/ChannelSelect.hpp>
#include <ofxgrip/ofx/components/MaskMix.hpp>
#include <ofxgrip/ofx/components/TransformParameters.hpp>
#include <ofxgrip/ofx/ext/Natron.hpp>
#include <ofxgrip/ofx/ext/Nuke.hpp>

#include "PixelRig.hpp"

#include <mutex>

using namespace ofxgrip;
using namespace ofxgrip::minihost;
using namespace ofxgrip::testing;

namespace {

using Names = std::vector<std::string>;

/*! Doubles the first two channels of each plane, and adds what it reads of the motion to the color. */
class Planar final : public MultiPlaneEffect {
public:
	static inline std::mutex mutex;
	static inline Names rendered;
	static inline Names chosen;  /*!< Empty renders every plane. */

	Names planes(const RenderSnapshot& snapshot, const Names& present) const override { return chosen.empty() ? MultiPlaneEffect::planes(snapshot, present) : chosen; }
	std::map<std::string, Names> planesRead(const RenderSnapshot&) const override { return {{"Source", {nuke::kPlaneForwardMotion}}}; }

protected:
	void configure(EffectDescriptor& effect) override { effect.label = "Planar"; }
	void declare(ContextDescriptor& context) override { context.add<MaskMix>(); }
	Error filter(RenderFrame& frame, const InputImage& source) override
	{
		{
			std::lock_guard<std::mutex> lock(mutex);
			rendered.push_back(frame.plane);
		}
		const InputImage* motion = frame.plane == nuke::kPlaneColour ? frame.inputPlane("Source", {nuke::kPlaneForwardMotion}) : nullptr;
		return frame.forEachBand([&](const RectI& band) {
			for (int y = band.y1; y < band.y2; ++y) {
				for (int x = band.x1; x < band.x2; ++x) {
					for (std::size_t c = 0; c < componentCount(frame.output.desc.components); ++c) {
						float value = readComponent(source.view.pixel(x, y), source.view.desc.depth, c);
						if (c < 2) {
							value *= 2;
							value += motion != nullptr ? readComponent(motion->view.pixel(x, y), motion->view.desc.depth, c) : 0.0f;
						}
						writeComponent(frame.output.pixel(x, y), frame.output.desc.depth, c, value);
					}
				}
			}
		});
	}
};

/*! Puts another view of the source in the output. */
class OtherView final : public FilterEffect {
public:
	static inline int count{0};
	static inline std::string name;

protected:
	void configure(EffectDescriptor& effect) override
	{
		effect.label = "Other View";
		nuke::declarePlanes(effect);
		nuke::declareViews(effect);
	}
	void declare(ContextDescriptor& context) override
	{
		context.add<nuke::Views>([](ImageEffect&, Time time, int view, const RenderSnapshot&) {
			return std::map<std::string, std::vector<nuke::ViewFrames>>{{"Source", {{{time, time}, view}, {{time, time}, 1 - view}}}};
		});
	}
	Error created() override
	{
		count = nuke::viewCount(*this);
		name = nuke::viewName(*this, 1);
		return Error::none();
	}
	Error filter(RenderFrame& frame, const InputImage& source) override
	{
		const InputImage* other = frame.inputPlane("Source", {.view = 1 - nuke::view(frame.args)});
		frame.output.copyFrom((other != nullptr ? *other : source).view);
		return Error::none();
	}
};

class Mover final : public TransformEffect {
public:
	static inline bool onlyMatrix{true};
	Transform2D transform(const RenderSnapshot& snapshot) const override { return parameters_->matrix(snapshot); }
	bool matrixOnly(const RenderSnapshot&) const override { return onlyMatrix; }

protected:
	void configure(EffectDescriptor& effect) override { effect.label = "Mover"; }
	void declare(ContextDescriptor& context) override
	{
		parameters_ = &context.add<TransformParameters>();
		context.add<MaskMix>();
	}

private:
	TransformParameters* parameters_{nullptr};
};

class Panel final : public ImageEffect {
public:
	static inline std::optional<nuke::Camera> seen;
	void describe(EffectDescriptor& effect) override
	{
		effect.label = "Panel";
		effect.description = "**Bold**";
		natron::declareMarkdown(effect);
		natron::declareHostMasking(effect);
		natron::declareHostMixing(effect);
		natron::declareChannelSelector(effect, Components::RGB);
		natron::declareOverlay(effect, "Point2D", {"center"});
		natron::declareOverlay(effect, "Point2D", {"other"});
	}
	void describeInContext(ContextDescriptor& context) override
	{
		const GroupParam group = context.params().addGroup("group").label("Group").extension(nuke::tab());
		context.params().addDouble2D("center").parent(group).extension(nuke::layout(nuke::Layout::SameLine)).extension(nuke::layoutPadding(12));
		context.params().addDouble2D("other").parent(group);
		choice_ = context.params().addChoice("plane").option("One").option("Two").defaultIndex(1).extension(natron::cascading());
		camera_ = &context.add<nuke::CameraInput>("Camera", "Shot Camera");
		context.add<ChannelSelect>();
	}
	Error render(RenderFrame& frame) override
	{
		seen = camera_->in(frame.snapshot);
		return Error::none();
	}
	Error setOptions(const Names& options) { return natron::setOptions(*this, choice_, options); }

private:
	ChoiceParam choice_;
	nuke::CameraInput* camera_{nullptr};
};

HostOptions nukeHost()
{
	HostOptions options = HostOptions::nuke();
	options.cameraSuite = true;
	return options;
}

float channel(const ImageBuffer& image, int x, int y, std::size_t c)
{
	return readComponent(image.view().pixel(x, y), image.desc().depth, c);
}

}  // namespace

// ---- planes -------------------------------------------------------------------------------------

TEST(HostPlanes, EachPlaneTheHostAsksForIsAFrameOfItsOwn)
{
	for (const HostOptions& options : {HostOptions::nuke(), HostOptions::natron()}) {
		SCOPED_TRACE(options.name);
		EffectRig<Planar> rig(options);
		Instance& instance = rig.open(kOfxImageEffectContextFilter);
		instance.setInput("Source", flat({0.25f, 0.5f, 0.75f, 1}));
		instance.setPlane("Source", nuke::kPlaneForwardMotion, flat({3, -4, 0, 0}, Components::XY));
		instance.setPlane("Source", nuke::kPlaneDisparityLeft, flat({1, 1, 0, 0}, Components::XY));
		Planar::rendered.clear();
		RenderRequest request;
		request.planes = {nuke::kPlaneColour, nuke::kPlaneForwardMotion};
		const RenderResult result = instance.render(request);
		expectPixel(result, 3, 3, {3.5f, -3, 0.75f, 1});
		EXPECT_EQ(Planar::rendered, (Names{nuke::kPlaneColour, nuke::kPlaneForwardMotion}));
		ASSERT_EQ(result.planes.size(), 1u);
		const ImageBuffer& motion = result.planes.at(nuke::kPlaneForwardMotion);
		ASSERT_EQ(motion.desc().components, Components::XY);
		EXPECT_FLOAT_EQ(channel(motion, 5, 2, 0), 6);
		EXPECT_FLOAT_EQ(channel(motion, 5, 2, 1), -8);
	}
}

TEST(HostPlanes, AMaskLimitsEveryPlane)
{
	EffectRig<Planar> rig(HostOptions::natron());
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0, 0, 0, 1}));
	instance.setPlane("Source", nuke::kPlaneForwardMotion, flat({3, -4, 0, 0}, Components::XY));
	instance.setParam("mix", {0.5});
	RenderRequest request;
	request.planes = {nuke::kPlaneForwardMotion};
	const RenderResult result = instance.render(request);
	ASSERT_TRUE(result.ok());
	EXPECT_FLOAT_EQ(channel(result.planes.at(nuke::kPlaneForwardMotion), 5, 2, 0), 4.5f);
	EXPECT_FLOAT_EQ(channel(result.planes.at(nuke::kPlaneForwardMotion), 5, 2, 1), -6);
}

TEST(HostPlanes, AHostWithoutPlanesRendersTheColor)
{
	EffectRig<Planar> rig;
	EXPECT_FALSE(rig.host.descriptorProps()->has(nuke::kPropMultiPlanar));
	EXPECT_EQ(rig.host.contextClipProps(kOfxImageEffectContextFilter, "Source")->getStrings(kOfxImageEffectPropSupportedComponents), Names{kOfxImageComponentRGBA});
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0.25f, 0.5f, 0.75f, 1}));
	Planar::rendered.clear();
	expectPixel(instance.render({}), 3, 3, {0.5f, 1, 0.75f, 1});
	EXPECT_EQ(Planar::rendered, Names{nuke::kPlaneColour});
}

TEST(HostPlanes, AnswersWhatItReadsAndRenders)
{
	EffectRig<Planar> rig(HostOptions::natron());
	PropSet& descriptor = *rig.host.descriptorProps();
	EXPECT_EQ(descriptor.getInt(nuke::kPropMultiPlanar), 1);
	EXPECT_EQ(descriptor.getInt(nuke::kPropPassThroughComponents), 1);
	const Names components = rig.host.contextClipProps(kOfxImageEffectContextFilter, "Source")->getStrings(kOfxImageEffectPropSupportedComponents);
	EXPECT_NE(std::find(components.begin(), components.end(), natron::kComponentXY), components.end());
	EXPECT_NE(std::find(components.begin(), components.end(), nuke::kComponentMotionVectors), components.end());

	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0, 0, 0, 1}));
	instance.setPlane("Source", nuke::kPlaneForwardMotion, flat({3, -4, 0, 0}, Components::XY));
	Planar::chosen = {nuke::kPlaneColour};
	PropSet in;
	in.setDouble(kOfxPropTime, 2);
	PropSet out;
	EXPECT_EQ(instance.send(nuke::kActionGetClipComponents, in, out), kOfxStatOK);
	Planar::chosen.clear();
	EXPECT_EQ(out.getStrings("uk.co.thefoundry.OfxNeededComp_Output"), Names{nuke::kPlaneColour});
	EXPECT_EQ(out.getStrings("uk.co.thefoundry.OfxNeededComp_Source"), (Names{nuke::kPlaneColour, nuke::kPlaneForwardMotion}));
	EXPECT_EQ(out.getStrings("uk.co.thefoundry.OfxNeededComp_Mask"), Names{nuke::kPlaneColour});
	EXPECT_EQ(out.getString(nuke::kPropPassThroughClip), "Source");
}

TEST(HostPlanes, AnActionNoComponentKnowsHasTheHostsDefault)
{
	EffectRig<Planar> rig(HostOptions::natron());
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	PropSet in;
	PropSet out;
	EXPECT_EQ(instance.send("com.example.unknown", in, out), kOfxStatReplyDefault);
}

// ---- views --------------------------------------------------------------------------------------

TEST(HostViews, ARenderReadsAnotherView)
{
	HostOptions options = HostOptions::natron();
	options.views = {"left", "right"};
	EffectRig<OtherView> rig(options);
	EXPECT_EQ(rig.host.descriptorProps()->getInt(nuke::kPropViewAware), 1);
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	EXPECT_EQ(OtherView::count, 2);
	EXPECT_EQ(OtherView::name, "right");
	instance.setInput("Source", flat({1, 0, 0, 1}));
	instance.setPlane("Source", nuke::kPlaneColour, flat({0, 1, 0, 1}, Components::RGBA, {0, 0, kWidth, kHeight + 4}), 1);
	expectPixel(instance.render({}), 3, 3, {0, 1, 0, 1});
	RenderRequest right;
	right.view = 1;
	expectPixel(instance.render(right), 3, 3, {1, 0, 0, 1});
	EXPECT_EQ(nuke::regionOfDefinition(rig.effect(), "Source", 0, 1), (std::optional<RectD>(RectD{0, 0, kWidth, kHeight + 4})));

	PropSet in;
	in.setDouble(kOfxPropTime, 5);
	in.setInt(nuke::kPropView, 1);
	PropSet out;
	EXPECT_EQ(instance.send(nuke::kActionGetFrameViewsNeeded, in, out), kOfxStatOK);
	EXPECT_EQ(out.getDoubles("OfxImageClipPropFrameRangeView_Source"), (std::vector<double>{5, 5, 1, 5, 5, 0}));
}

TEST(HostViews, AHostWithoutViewsHasOne)
{
	EffectRig<OtherView> rig(HostOptions::nuke());
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	EXPECT_EQ(OtherView::count, 1);
	EXPECT_EQ(OtherView::name, "");
	instance.setInput("Source", flat({1, 0, 0, 1}));
	expectPixel(instance.render({}), 3, 3, {1, 0, 0, 1});
}

// ---- transforms ----------------------------------------------------------------------------------

TEST(HostTransforms, TheMatrixIsInPixels)
{
	EffectRig<Mover> rig(HostOptions::natron());
	EXPECT_EQ(rig.host.descriptorProps()->getInt(nuke::kPropCanTransform), 1);
	rig.project.pixelAspect = 2;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.clipProps(kOfxImageEffectOutputClipName)->setDouble(kOfxImagePropPixelAspectRatio, 2);
	instance.setInput("Source", flat({1, 0, 0, 1}));
	instance.setParam("translate", {8, 4});
	std::vector<double> matrix;
	std::string clip;
	ASSERT_EQ(instance.transform(0, {0.5, 0.5}, matrix, clip), kOfxStatOK);
	EXPECT_EQ(clip, "Source");
	EXPECT_EQ(matrix, (std::vector<double>{1, 0, 2, 0, 1, 2, 0, 0, 1}));
}

TEST(HostTransforms, TheHostRendersWhatAMatrixDoesNotSay)
{
	EffectRig<Mover> rig(HostOptions::natron());
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({1, 0, 0, 1}));
	std::vector<double> matrix;
	std::string clip;
	EXPECT_EQ(instance.transform(0, {1, 1}, matrix, clip, Field::Lower), kOfxStatReplyDefault);
	instance.setParam("mix", {0.5});
	EXPECT_EQ(instance.transform(0, {1, 1}, matrix, clip), kOfxStatReplyDefault);
	instance.setParam("mix", {1});
	EXPECT_EQ(instance.transform(0, {1, 1}, matrix, clip), kOfxStatOK);
	instance.setInput("Mask", flat({1, 0, 0, 0}, Components::Alpha));
	EXPECT_EQ(instance.transform(0, {1, 1}, matrix, clip), kOfxStatReplyDefault);
	instance.disconnect("Mask");
	Mover::onlyMatrix = false;
	EXPECT_EQ(instance.transform(0, {1, 1}, matrix, clip), kOfxStatReplyDefault);
	Mover::onlyMatrix = true;
}

TEST(HostTransforms, AHostThatTakesNoneIsNotTold)
{
	EffectRig<Mover> rig;
	EXPECT_FALSE(rig.host.descriptorProps()->has(nuke::kPropCanTransform));
}

// ---- the control panel and cameras -----------------------------------------------------------------

TEST(HostPanel, NukeGetsItsLayout)
{
	EffectRig<Panel> rig(nukeHost());
	const minihost::ParamSet& params = *rig.host.contextParams(kOfxImageEffectContextFilter);
	EXPECT_EQ(params.find("group")->props().getInt(nuke::kParamPropGroupIsTab), 1);
	EXPECT_EQ(params.find("center")->props().getInt(nuke::kParamPropLayoutHint), 2);
	EXPECT_EQ(params.find("center")->props().getInt(nuke::kParamPropLayoutPadWidth), 12);
	EXPECT_NE(params.find("processRed"), nullptr);
	const PropSet& descriptor = *rig.host.descriptorProps();
	for (const char* name : {natron::kPropHostMasking, natron::kPropHostMixing, natron::kPropChannelSelector, natron::kPropNativeOverlays, natron::kPropDescriptionIsMarkdown}) {
		EXPECT_FALSE(descriptor.has(name)) << name;
	}
}

TEST(HostPanel, NatronDoesWhatItOffers)
{
	EffectRig<Panel> rig(HostOptions::natron());
	const PropSet& descriptor = *rig.host.descriptorProps();
	EXPECT_EQ(descriptor.getInt(natron::kPropHostMasking), 1);
	EXPECT_EQ(descriptor.getInt(natron::kPropHostMixing), 1);
	EXPECT_EQ(descriptor.getInt(natron::kPropDescriptionIsMarkdown), 1);
	EXPECT_EQ(descriptor.getString(kOfxPropPluginDescription), "**Bold**");
	EXPECT_EQ(descriptor.getString(natron::kPropChannelSelector), kOfxImageComponentRGB);
	EXPECT_EQ(descriptor.getStrings(natron::kPropNativeOverlays), (Names{"NatronNativeOverlayType_Point2D_NatronNativeOverlayParameterName_center", "NatronNativeOverlayType_Point2D_NatronNativeOverlayParameterName_other"}));
	const minihost::ParamSet& params = *rig.host.contextParams(kOfxImageEffectContextFilter);
	EXPECT_EQ(params.find("plane")->props().getInt(natron::kPropCascadingChoice), 1);
	// The host's own switches take the block's place.
	EXPECT_EQ(params.find("processRed"), nullptr);

	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	EXPECT_TRUE(rig.effect().setOptions({"Color", "Depth/Near", "Depth/Far"}).ok());
	EXPECT_EQ(instance.param("plane")->props().getStrings(kOfxParamPropChoiceOption), (Names{"Color", "Depth/Near", "Depth/Far"}));
	EXPECT_TRUE(natron::drawsOverlay(rig.effect().host().profile(), "Point2D"));
	EXPECT_FALSE(natron::drawsOverlay(rig.effect().host().profile(), "Point"));
	instance.props().setStrings(natron::kPropExtraPlanes, {"a", "b"});
	EXPECT_EQ(natron::extraPlanes(rig.effect()), (Names{"a", "b"}));
}

TEST(HostPanel, OptionsStayWhereTheHostKeepsThem)
{
	EffectRig<Panel> rig(nukeHost());
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	EXPECT_EQ(rig.effect().setOptions({"Color"}).code(), ErrorCode::Unsupported);
	EXPECT_EQ(instance.param("plane")->props().getStrings(kOfxParamPropChoiceOption), (Names{"One", "Two"}));
}

TEST(HostCamera, ARenderReadsTheConnectedCamera)
{
	EffectRig<Panel> rig(nukeHost());
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({1, 0, 0, 1}));
	Panel::seen = nuke::Camera{};
	ASSERT_TRUE(instance.render({}).ok());
	EXPECT_EQ(Panel::seen, std::nullopt);

	nuke::Camera expected;
	expected.projection = nuke::Camera::Projection::Orthographic;
	expected.focalLength = 35;
	expected.windowScale = {2, 3};
	expected.position[3] = 7;
	instance.setCamera("Camera", {{nuke::kCameraProjection, {1}}, {nuke::kCameraFocalLength, {35}}, {nuke::kCameraWindowScale, {2, 3}}, {nuke::kCameraPositionMatrix, {expected.position.begin(), expected.position.end()}}});
	ASSERT_TRUE(instance.render({}).ok());
	EXPECT_EQ(Panel::seen, expected);
}

// ---- Natron --------------------------------------------------------------------------------------

TEST(NatronHost, IsKnownUnderAnotherName)
{
	HostOptions options = HostOptions::natron();
	options.name = "uk.co.thefoundry.nuke";
	EffectRig<Panel> rig(options);
	rig.open(kOfxImageEffectContextFilter);
	const HostProfile& profile = rig.effect().host().profile();
	EXPECT_EQ(profile.family, HostFamily::Natron);
	EXPECT_TRUE(natron::available(profile));
	EXPECT_TRUE(profile.has(Quirk::FullDynamicUi));
	EXPECT_FALSE(profile.has(Quirk::NativeXYHandles));
}

TEST(NatronPlane, HasANameThatStatesItsChannels)
{
	const natron::Plane depth{"com.example.depth", "Depth", "", {"Z"}};
	EXPECT_EQ(depth.string(), "NatronOfxImageComponentsPlaneName_com.example.depth_PlaneLabel_Depth_Channel_Z");
	const natron::Plane motion{"motion", "", "Motion", {"X", "Y"}};
	const natron::Plane both{"p", "Position", "World", {"X", "Y", "Z"}};
	for (const natron::Plane& plane : {depth, motion, both}) {
		EXPECT_EQ(natron::Plane::parse(plane.string()), plane) << plane.string();
	}
	EXPECT_EQ(natron::Plane::parse(nuke::kPlaneColour), std::nullopt);
	EXPECT_EQ(natron::Plane::parse(natron::kPlaneNamePrefix), std::nullopt);

	Components components{};
	EXPECT_TRUE(parseOfxComponents(depth.string(), components));
	EXPECT_EQ(components, Components::Alpha);
	EXPECT_TRUE(parseOfxComponents(motion.string(), components));
	EXPECT_EQ(components, Components::XY);
	EXPECT_TRUE(parseOfxComponents(both.string(), components));
	EXPECT_EQ(components, Components::RGB);
	EXPECT_TRUE(parseOfxComponents(nuke::kComponentStereoDisparity, components));
	EXPECT_EQ(components, Components::XY);
}
