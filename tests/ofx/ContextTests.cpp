// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The OpenFX contexts through the adapter and the mini host: each context's clips, the
// parameters the host controls, and a transition, a retimer, and a paint effect that render.
#include <ofxgrip/minihost/MiniHost.hpp>
#include <ofxgrip/ofx/Plugin.hpp>

#include "ofxImageEffect.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace ofxgrip;
using namespace ofxgrip::minihost;

namespace {

constexpr int kWidth = 4;
constexpr int kHeight = 2;

float level(const InputImage* image, int x, int y)
{
	return image != nullptr && image->connected ? readComponent(image->view.pixel(x, y), image->view.desc.depth, 0) : -1.0f;
}

/*! Mixes, retimes, or paints, whichever context it runs in. */
class ContextEffect : public Effect {
public:
	Error onIsIdentity(const IsIdentityArgs&, const RenderSnapshot&, std::string&, Time&, bool& identity) override
	{
		identity = passThrough;
		return Error::none();
	}
	Error onInstanceChanged(const ChangeEvent& event) override
	{
		if (event.name == "amount" && event.reason == ChangeReason::UserEdited) {
			writeError = services().parameters().setCurrent(300, Value(0.9));
			deleteError = services().parameters().deleteAllKeyframes(300);
		}
		return Error::none();
	}
	Error render(RenderContext& context) override
	{
		last = context.snapshot.info();
		inputNames.clear();
		for (const InputImage& input : context.inputs) {
			inputNames.push_back(input.clip);
		}
		instanceContext = ofxServices().context();
		for (int y = 0; y < kHeight; ++y) {
			for (int x = 0; x < kWidth; ++x) {
				const float value = valueAt(context, x, y);
				for (std::size_t c = 0; c < 4; ++c) {
					writeComponent(context.output.pixel(x, y), context.output.desc.depth, c, c == 3 ? 1.0f : value);
				}
			}
		}
		return Error::none();
	}

	static inline RenderInfo last;
	static inline std::vector<std::string> inputNames;
	static inline EffectKind instanceContext{};
	static inline bool passThrough{false};
	static inline Error writeError;
	static inline Error deleteError;

private:
	static float mix(float a, float b, double t) { return a + (b - a) * static_cast<float>(t); }
	float valueAt(RenderContext& context, int x, int y)
	{
		const RenderInfo& info = context.snapshot.info();
		if (info.transition) {
			return mix(level(context.input("SourceFrom"), x, y), level(context.input("SourceTo"), x, y), *info.transition);
		}
		if (info.sourceTime) {
			const Time before = std::floor(*info.sourceTime);
			return mix(level(context.inputAt("Source", before), x, y), level(context.inputAt("Source", std::ceil(*info.sourceTime)), x, y), *info.sourceTime - before);
		}
		if (const InputImage* brush = context.input("Brush")) {
			return mix(level(context.input("Source"), x, y), 1.0f, level(brush, x, y));
		}
		return level(context.source(), x, y);
	}
};

std::shared_ptr<ImageBuffer> flat(float value, Components components = Components::RGBA)
{
	ImageDesc desc;
	desc.bounds = {0, 0, kWidth, kHeight};
	desc.regionOfDefinition = desc.bounds;
	desc.components = components;
	auto image = std::make_shared<ImageBuffer>(desc);
	for (int y = 0; y < kHeight; ++y) {
		for (int x = 0; x < kWidth; ++x) {
			for (std::size_t c = 0; c < componentCount(components); ++c) {
				writeComponent(image->view().pixel(x, y), desc.depth, c, value);
			}
		}
	}
	return image;
}

EffectManifest manifestOf(EffectKind kind)
{
	EffectManifest m;
	m.identity.ofxId = "com.belisoful.ofxgrip.context";
	m.identity.uuid = "33333333-3333-4333-8333-333333333333";
	m.identity.name = "Context";
	m.identity.grouping = "OfxGrip Tests";
	m.identity.kind = kind;
	m.version = Version{1, 0, 0};
	m.parameters.push_back(ParameterSpec::floatParam(100, "amount", "Amount", 0.5, 0, 1));
	return m;
}

class Contexts : public ::testing::Test {
protected:
	void TearDown() override
	{
		ContextEffect::passThrough = false;
		instance_.reset();
		host_.reset();
		PluginRegistry::instance().clear();
	}

	OfxStatus describe(EffectManifest manifest, HostOptions options = HostOptions::spec())
	{
		host_ = std::make_unique<MiniHost>(std::move(options));
		const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<ContextEffect>>(std::move(manifest)));
		const OfxStatus status = host_->load(PluginRegistry::instance().plugin(index), "/tmp/Context.ofx.bundle");
		return status == kOfxStatOK ? host_->describe() : status;
	}

	void start(EffectManifest manifest, const char* context)
	{
		ASSERT_EQ(describe(std::move(manifest)), kOfxStatOK);
		EXPECT_EQ(host_->contextProblems(), std::vector<std::string>{});
		Project project;
		project.width = kWidth;
		project.height = kHeight;
		project.lastFrame = 8;
		instance_ = host_->createInstance(context, project);
		ASSERT_NE(instance_, nullptr);
	}

	float render(Time time)
	{
		RenderRequest request;
		request.time = time;
		const RenderResult result = instance_->render(request);
		EXPECT_TRUE(result.ok());
		return readComponent(result.image.view().pixel(1, 1), result.image.desc().depth, 0);
	}

	std::vector<std::string> paramNames(const char* context) const
	{
		std::vector<std::string> out;
		for (const auto& param : host_->contextParams(context)->params()) {
			out.push_back(param->name());
		}
		return out;
	}

	std::unique_ptr<MiniHost> host_;
	std::unique_ptr<Instance> instance_;
};

using Names = std::vector<std::string>;

TEST_F(Contexts, ATransitionRendersTheHostsProgress)
{
	start(manifestOf(EffectKind::Transition), kOfxImageEffectContextTransition);
	EXPECT_EQ(host_->contextClips(kOfxImageEffectContextTransition), (Names{"SourceFrom", "SourceTo", "Output"}));
	instance_->setInput("SourceFrom", flat(0.0f));
	instance_->setInput("SourceTo", flat(1.0f));
	EXPECT_FLOAT_EQ(render(0), 0.0f);
	EXPECT_FLOAT_EQ(render(2), 0.25f) << "the host runs the transition over the project's range";
	EXPECT_FLOAT_EQ(render(8), 1.0f);
	EXPECT_EQ(ContextEffect::instanceContext, EffectKind::Transition);
	EXPECT_FALSE(ContextEffect::last.sourceTime.has_value());
	instance_->setParam("Transition", {0.75});
	EXPECT_FLOAT_EQ(render(2), 0.75f);
}

TEST_F(Contexts, ARetimerReadsTheFramesAroundTheSourceTime)
{
	start(manifestOf(EffectKind::Retimer), kOfxImageEffectContextRetimer);
	EXPECT_EQ(host_->descriptorProps()->getInt(kOfxImageEffectPropTemporalClipAccess), 1);
	EXPECT_EQ(host_->contextClipProps(kOfxImageEffectContextRetimer, "Source")->getInt(kOfxImageEffectPropTemporalClipAccess), 1);
	for (int frame = 0; frame <= 8; ++frame) {
		instance_->setInputAt("Source", frame, flat(static_cast<float>(frame) / 10.0f));
	}
	instance_->setInput("Source", flat(9.0f));
	EXPECT_FLOAT_EQ(render(3), 0.3f) << "normal speed until the host says otherwise";
	instance_->setParam("SourceTime", {5.5});
	EXPECT_FLOAT_EQ(render(3), 0.55f);
	EXPECT_EQ(ContextEffect::last.time, 3.0);
	EXPECT_EQ(ContextEffect::last.sourceTime, std::optional<Time>(5.5));
	EXPECT_FALSE(ContextEffect::last.transition.has_value());

	std::map<std::string, std::vector<FrameRange>> frames;
	EXPECT_EQ(instance_->framesNeeded(3, frames), kOfxStatOK);
	ASSERT_EQ(frames["Source"].size(), 1u);
	EXPECT_EQ(frames["Source"][0].first, 5.0);
	EXPECT_EQ(frames["Source"][0].last, 6.0);
	instance_->setParam("SourceTime", {4.0});
	EXPECT_EQ(instance_->framesNeeded(3, frames), kOfxStatOK);
	EXPECT_EQ(frames["Source"][0].first, 4.0);
	EXPECT_EQ(frames["Source"][0].last, 4.0) << "a whole source time needs one frame";
}

TEST_F(Contexts, AnIdentityNamesTheContextsOwnSource)
{
	ContextEffect::passThrough = true;
	RenderRequest request;
	request.time = 3;
	start(manifestOf(EffectKind::Transition), kOfxImageEffectContextTransition);
	instance_->setInput("SourceFrom", flat(0.3f));
	RenderResult result = instance_->render(request);
	EXPECT_TRUE(result.wasIdentity);
	EXPECT_EQ(result.identityClip, "SourceFrom") << "a transition has no Source";
	EXPECT_EQ(result.identityTime, 3.0);

	instance_.reset();
	host_.reset();
	PluginRegistry::instance().clear();
	start(manifestOf(EffectKind::Retimer), kOfxImageEffectContextRetimer);
	instance_->setInputAt("Source", 6, flat(0.6f));
	instance_->setParam("SourceTime", {6.0});
	result = instance_->render(request);
	EXPECT_TRUE(result.wasIdentity);
	EXPECT_EQ(result.identityClip, "Source");
	EXPECT_EQ(result.identityTime, 6.0) << "the source time, not the output time";
	EXPECT_FLOAT_EQ(readComponent(result.image.view().pixel(1, 1), result.image.desc().depth, 0), 0.6f);
}

TEST_F(Contexts, APaintEffectBlendsThroughAnAlphaBrush)
{
	start(manifestOf(EffectKind::Paint), kOfxImageEffectContextPaint);
	EXPECT_EQ(host_->contextClipProps(kOfxImageEffectContextPaint, "Brush")->getStrings(kOfxImageEffectPropSupportedComponents), Names{kOfxImageComponentAlpha});
	EXPECT_EQ(paramNames(kOfxImageEffectContextPaint), (Names{"amount", "ofxgrip_state"}));
	instance_->setInput("Source", flat(0.2f));
	instance_->setInput("Brush", flat(0.5f, Components::Alpha));
	EXPECT_FLOAT_EQ(render(0), 0.6f);
	instance_->setInput("Brush", flat(0.0f, Components::Alpha));
	EXPECT_FLOAT_EQ(render(0), 0.2f);
}

TEST_F(Contexts, OneEffectHasItsOwnClipsInEachContext)
{
	EffectManifest m = manifestOf(EffectKind::Filter);
	m.identity.extraContexts = {EffectKind::General, EffectKind::Generator, EffectKind::Transition, EffectKind::Retimer, EffectKind::Paint};
	m.clips = {ClipSpec{"Source", "Source", false, false, false, {Components::RGBA}}, ClipSpec{"Matte", "Matte", false, true, false, {Components::Alpha}}};
	ASSERT_EQ(describe(m), kOfxStatOK);
	EXPECT_EQ(host_->describedContexts().size(), 6u);
	EXPECT_EQ(host_->contextProblems(), Names{});
	EXPECT_EQ(host_->contextClips(kOfxImageEffectContextFilter), (Names{"Source", "Matte", "Output"}));
	EXPECT_EQ(host_->contextClips(kOfxImageEffectContextGenerator), (Names{"Matte", "Output"}));
	EXPECT_EQ(host_->contextClips(kOfxImageEffectContextTransition), (Names{"SourceFrom", "SourceTo", "Matte", "Output"}));
	EXPECT_EQ(host_->contextClips(kOfxImageEffectContextRetimer), (Names{"Source", "Matte", "Output"}));
	EXPECT_EQ(host_->contextClips(kOfxImageEffectContextPaint), (Names{"Source", "Brush", "Matte", "Output"}));
	EXPECT_EQ(host_->contextClipProps(kOfxImageEffectContextFilter, "Matte")->getInt(kOfxImageClipPropOptional), 1);
	EXPECT_EQ(host_->contextClipProps(kOfxImageEffectContextGeneral, "Matte")->getInt(kOfxImageClipPropOptional), 0) << "a general effect can require any clip";

	Project project;
	project.width = kWidth;
	project.height = kHeight;
	project.lastFrame = 8;
	const auto rendersIn = [&](const char* context, EffectKind kind, const Names& inputs) {
		instance_ = host_->createInstance(context, project);
		ASSERT_NE(instance_, nullptr) << context;
		render(1);
		EXPECT_EQ(ContextEffect::instanceContext, kind);
		EXPECT_EQ(ContextEffect::inputNames, inputs) << context;
		EXPECT_EQ(ContextEffect::last.clips.size(), inputs.size() + 1) << "the timing covers this context's clips and the output";
		EXPECT_EQ(ContextEffect::last.transition.has_value(), kind == EffectKind::Transition);
	};
	rendersIn(kOfxImageEffectContextFilter, EffectKind::Filter, Names{"Source", "Matte"});
	rendersIn(kOfxImageEffectContextGenerator, EffectKind::Generator, Names{"Matte"});
	rendersIn(kOfxImageEffectContextTransition, EffectKind::Transition, Names{"SourceFrom", "SourceTo", "Matte"});
	rendersIn(kOfxImageEffectContextPaint, EffectKind::Paint, Names{"Source", "Brush", "Matte"});
}

TEST_F(Contexts, AGeneratorReadsItsOptionalClips)
{
	EffectManifest m = manifestOf(EffectKind::Generator);
	ParameterSpec well;
	well.id = 200;
	well.key = "backdrop";
	well.type = ParameterType::ImageRef;
	well.label = "Backdrop";
	m.parameters.push_back(well);
	start(m, kOfxImageEffectContextGenerator);
	EXPECT_EQ(host_->contextClips(kOfxImageEffectContextGenerator), (Names{"backdrop", "Output"}));
	EXPECT_FLOAT_EQ(render(0), -1.0f) << "an unconnected clip";
	instance_->setInput("backdrop", flat(0.4f));
	EXPECT_FLOAT_EQ(render(0), 0.4f);
}

TEST_F(Contexts, TheRequiredParameterIsTheHostsOwn)
{
	EffectManifest m = manifestOf(EffectKind::Transition);
	HostOptions options = HostOptions::spec();
	options.maxPages = 4;
	ASSERT_EQ(describe(m, options), kOfxStatOK);
	EXPECT_EQ(paramNames(kOfxImageEffectContextTransition), (Names{"amount", "ofxgrip_state", "Transition", "ofxgrip_page"}));
	for (const auto& param : host_->contextParams(kOfxImageEffectContextTransition)->params()) {
		if (param->name() == "ofxgrip_page") {
			const std::vector<std::string> children = param->props().getStrings(kOfxParamPropPageChild);
			EXPECT_EQ(std::count(children.begin(), children.end(), "Transition"), 0) << "the host places it";
		}
	}
}

TEST_F(Contexts, AnEffectMayDeclareTheRequiredParameterToReadItById)
{
	EffectManifest m = manifestOf(EffectKind::Transition);
	m.parameters.push_back(ParameterSpec::floatParam(300, "Transition", "Transition", 0, 0, 1));
	start(m, kOfxImageEffectContextTransition);
	const Names names = paramNames(kOfxImageEffectContextTransition);
	EXPECT_EQ(std::count(names.begin(), names.end(), "Transition"), 1);
	const Param* declared = host_->contextParams(kOfxImageEffectContextTransition)->find("Transition");
	EXPECT_EQ(const_cast<Param*>(declared)->props().getString(kOfxPropLabel, "none"), "none") << "the host labels it";
	EXPECT_EQ(instance_->instanceChanged("amount", 0), kOfxStatOK);
	EXPECT_EQ(ContextEffect::writeError.code(), ErrorCode::Unsupported) << "the host controls it";
	EXPECT_EQ(ContextEffect::deleteError.code(), ErrorCode::Unsupported);
	render(4);
	EXPECT_EQ(ContextEffect::last.transition, std::optional<double>(0.5));

	instance_.reset();
	host_.reset();
	PluginRegistry::instance().clear();
	m.parameters.back() = ParameterSpec::stringParam(300, "Transition", "Transition", "no");
	EXPECT_NE(describe(m), kOfxStatOK) << "OpenFX requires a double";
}

}  // namespace
