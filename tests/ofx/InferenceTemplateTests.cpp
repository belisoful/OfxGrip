// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The generator and clip templates through the adapter and the mini host: the placeholder, the
// generator's inputs in the signature, the clip lifecycle, and the clip output's path forms.
#include <ofxgrip/core/InferenceDiskCache.hpp>
#include <ofxgrip/minihost/MiniHost.hpp>
#include <ofxgrip/ofx/InferenceGenerator.hpp>
#include <ofxgrip/ofx/InferenceVideoEffect.hpp>
#include <ofxgrip/ofx/Plugin.hpp>

#include "../TestEnvironment.hpp"

#include "ofxImageEffect.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>

using namespace ofxgrip;
using namespace ofxgrip::minihost;

namespace {

/*! Fills a frame with the gray level its `level` input names, or answers with a clip path. */
class Painter final : public InferenceBackend {
public:
	bool isReady() const noexcept override { return ready.load(); }
	std::string identifier() const override { return "painter"; }
	Error run(const InferenceRequest& request, InferenceResult& result) override
	{
		++runs;
		while (hold.load()) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		if (fails) {
			return Error::make(ErrorCode::Render, "The model failed");
		}
		if (!clip.empty()) {
			result.outputs["video"] = InferenceItem(Value(clip));
			return Error::none();
		}
		ImageDesc desc;
		desc.bounds = {0, 0, 8, 4};
		desc.regionOfDefinition = desc.bounds;
		auto out = std::make_shared<ImageBuffer>(desc);
		const float level = static_cast<float>(request.inputs.at("level").value.toDouble(0));
		for (int y = 0; y < 4; ++y) {
			for (int x = 0; x < 8; ++x) {
				for (std::size_t c = 0; c < 4; ++c) {
					writeComponent(out->view().pixel(x, y), BitDepth::Float, c, c == 3 ? 1.0f : level);
				}
			}
		}
		result.outputs["image"] = InferenceItem(InferenceImage(std::move(out)));
		return Error::none();
	}
	std::atomic<bool> ready{true};
	std::atomic<bool> hold{false};
	std::atomic<int> runs{0};
	std::atomic<bool> fails{false};
	std::string clip;
};

std::shared_ptr<Painter> gPainter;
std::atomic<double> gLevel{0.25};
Effect* gTemplate = nullptr;

class LevelGenerator final : public InferenceGenerator {
public:
	LevelGenerator()
	{
		setInferenceBackend(gPainter);
		gTemplate = this;
	}
	std::map<std::string, InferenceItem> generatorInputs(const RenderSnapshot&) const override { return {{"level", InferenceItem(Value(gLevel.load()))}}; }
};

class ClipEffect : public InferenceVideoEffect {
public:
	ClipEffect()
	{
		setInferenceBackend(gPainter);
		gTemplate = this;
	}
	~ClipEffect() override { cancelGeneration(); }
	std::vector<InferenceVideoState> seen;
	std::mutex seenMutex;
	std::atomic<bool> drawsClip{true};

protected:
	void onGenerationStateChanged(InferenceVideoState state) override
	{
		std::lock_guard<std::mutex> lock(seenMutex);
		seen.push_back(state);
	}
	Error renderFromClip(RenderContext& context, const std::filesystem::path&, const RectI& window) override
	{
		if (!drawsClip) {
			return InferenceVideoEffect::renderFromClip(context, {}, window);
		}
		const ImageView target = context.output.subView(window);
		for (int y = window.y1; y < window.y2; ++y) {
			for (int x = window.x1; x < window.x2; ++x) {
				for (std::size_t c = 0; c < 4; ++c) {
					writeComponent(target.pixel(x, y), target.desc.depth, c, c == 0 || c == 3 ? 1.0f : 0.0f);
				}
			}
		}
		return Error::none();
	}
};

class ClipGenerator final : public InferenceVideoGenerator {
public:
	ClipGenerator()
	{
		setInferenceBackend(gPainter);
		gTemplate = this;
	}
};

EffectManifest manifestFor(EffectKind kind, const char* id)
{
	EffectManifest m;
	m.identity.ofxId = id;
	m.identity.uuid = "99999999-9999-4999-8999-999999999999";
	m.identity.name = "Template Test";
	m.identity.grouping = "OfxGrip Tests";
	m.identity.kind = kind;
	m.version = Version{1, 0, 0};
	m.capabilities.depths = {BitDepth::Float};
	m.capabilities.supportsTiles = false;
	return m;
}

class InferenceTemplateTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		PluginRegistry::instance().clear();
		gPainter = std::make_shared<Painter>();
		gLevel = 0.25;
		gTemplate = nullptr;
	}
	void TearDown() override
	{
		instance_.reset();
		host_.reset();
		PluginRegistry::instance().clear();
		gPainter.reset();
		gTemplate = nullptr;
	}
	template <typename E>
	void start(EffectKind kind)
	{
		const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<E>>(manifestFor(kind, "com.belisoful.ofxgrip.templatetest")));
		ASSERT_GE(index, 0);
		host_ = std::make_unique<MiniHost>(HostOptions::spec());
		ASSERT_EQ(host_->load(PluginRegistry::instance().plugin(index), "/tmp/template.ofx.bundle"), kOfxStatOK);
		ASSERT_EQ(host_->describe(), kOfxStatOK);
		Project project;
		project.width = 8;
		project.height = 4;
		instance_ = host_->createInstance(kind == EffectKind::Generator ? kOfxImageEffectContextGenerator : kOfxImageEffectContextFilter, project);
		ASSERT_NE(instance_, nullptr);
		ASSERT_NE(gTemplate, nullptr);
		if (kind != EffectKind::Generator) {
			instance_->setInput("Source", makeRampImage(8, 4, BitDepth::Float));
		}
	}
	/*! Saves the instance, closes it, and opens it from what the project holds. */
	void reopen()
	{
		instance_->prepareToSave();
		Project project;
		project.width = 8;
		project.height = 4;
		std::unique_ptr<Instance> opened = host_->createInstance(kOfxImageEffectContextFilter, project, {}, [this](minihost::ParamSet& params) { instance_->copySavedTo(params); });
		ASSERT_NE(opened, nullptr);
		instance_ = std::move(opened);
		instance_->setInput("Source", makeRampImage(8, 4, BitDepth::Float));
	}
	float renderedRed(int x = 5)
	{
		RenderResult result = instance_->render(RenderRequest{});
		EXPECT_TRUE(result.ok());
		return readComponent(result.image.view().pixel(x, 2), result.image.desc().depth, 0);
	}
	template <typename E>
	E& effect()
	{
		return *static_cast<E*>(gTemplate);
	}
	static bool waitFor(const std::function<bool()>& done)
	{
		for (int i = 0; i < 2000 && !done(); ++i) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return done();
	}
	std::unique_ptr<MiniHost> host_;
	std::unique_ptr<Instance> instance_;
};

}  // namespace

TEST(InferenceTemplates, AClipOutputNamesAPathOrAFileURL)
{
	EXPECT_EQ(clipPathFromOutput(Value(std::string("/tmp/clip.mov"))), std::filesystem::path("/tmp/clip.mov"));
	EXPECT_EQ(clipPathFromOutput(Value(std::string("file:///tmp/my%20clip.mov"))), std::filesystem::path("/tmp/my clip.mov"));
	EXPECT_EQ(clipPathFromOutput(Value(std::string("file:///C:/clips/a.mp4"))), std::filesystem::path("C:/clips/a.mp4"));
	// The text is UTF-8 on every platform.
	const std::filesystem::path accented(u8"/tmp/caf\u00e9 \u52d5\u753b.mov");
	EXPECT_EQ(clipPathFromOutput(Value(std::string("/tmp/caf\xC3\xA9 \xE5\x8B\x95\xE7\x94\xBB.mov"))), accented);
	EXPECT_EQ(clipPathFromOutput(Value(std::string("file:///tmp/caf%C3%A9%20%E5%8B%95%E7%94%BB.mov"))), accented);
	EXPECT_TRUE(clipPathFromOutput(Value(std::string("https://example.com/a.mp4"))).empty());
	EXPECT_TRUE(clipPathFromOutput(Value(3.0)).empty());
}

TEST_F(InferenceTemplateTest, AGeneratorDrawsItsPlaceholderUntilTheBackendIsReady)
{
	gPainter->ready = false;
	start<LevelGenerator>(EffectKind::Generator);
	EXPECT_EQ(renderedRed(), 0.0f);
	EXPECT_EQ(gPainter->runs.load(), 0);
	gPainter->ready = true;
	EXPECT_FLOAT_EQ(renderedRed(), 0.25f);
	EXPECT_EQ(gPainter->runs.load(), 1);
}

TEST_F(InferenceTemplateTest, AGeneratorsInputsKeyItsCache)
{
	start<LevelGenerator>(EffectKind::Generator);
	EXPECT_FLOAT_EQ(renderedRed(), 0.25f);
	EXPECT_FLOAT_EQ(renderedRed(), 0.25f);
	EXPECT_EQ(gPainter->runs.load(), 1);
	gLevel = 0.75;
	EXPECT_FLOAT_EQ(renderedRed(), 0.75f);
	EXPECT_EQ(gPainter->runs.load(), 2);
	gPainter->fails = true;
	gLevel = 0.5;
	EXPECT_EQ(renderedRed(), 0.0f);
}

TEST_F(InferenceTemplateTest, InputsThatDifferPastTheSixthDigitAreTwoInputs)
{
	gLevel = 0.12345671;
	start<LevelGenerator>(EffectKind::Generator);
	EXPECT_FLOAT_EQ(renderedRed(), 0.12345671f);
	gLevel = 0.12345679;
	EXPECT_FLOAT_EQ(renderedRed(), 0.12345679f);
	EXPECT_EQ(gPainter->runs.load(), 2);
}

TEST_F(InferenceTemplateTest, AStoredFrameOfAGeneratorServesItsTimeOnly)
{
	start<LevelGenerator>(EffectKind::Generator);
	const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("ofxgrip-inferencetemplate-disk-" + ofxgrip::testing::currentTestTag());
	const auto disk = std::make_shared<InferenceDiskCache>(dir, 1 << 20);
	disk->clear();
	LevelGenerator& generator = effect<LevelGenerator>();
	generator.setDiskCache(disk);
	RenderRequest request;
	ASSERT_TRUE(instance_->render(request).ok());
	request.time = 5;
	ASSERT_TRUE(instance_->render(request).ok());
	EXPECT_EQ(gPainter->runs.load(), 2) << "the backend can draw by the time";
	EXPECT_EQ(disk->fileCount(), 2u);
	generator.inferenceCache().clear();
	ASSERT_TRUE(instance_->render(request).ok());
	EXPECT_EQ(gPainter->runs.load(), 2) << "the folder holds this time";
	disk->clear();
}

TEST_F(InferenceTemplateTest, AClipGenerationMovesThroughItsStatesAndTheRenderFollows)
{
	gPainter->clip = "file:///tmp/generated%20clip.mov";
	start<ClipEffect>(EffectKind::Filter);
	ClipEffect& clip = effect<ClipEffect>();
	EXPECT_FALSE(clip.cacheEnabled());
	EXPECT_EQ(clip.generationState(), InferenceVideoState::Idle);
	const float source = renderedRed();
	EXPECT_GT(source, 0.0f);
	EXPECT_LT(source, 1.0f);

	clip.beginGeneration(0);
	ASSERT_TRUE(waitFor([&]() { return clip.generationState() == InferenceVideoState::Ready; }));
	EXPECT_EQ(clip.generatedClip(), std::filesystem::path("/tmp/generated clip.mov"));
	EXPECT_DOUBLE_EQ(clip.generationProgress(), 1.0);
	EXPECT_FLOAT_EQ(renderedRed(), 1.0f);
	{
		std::lock_guard<std::mutex> lock(clip.seenMutex);
		EXPECT_EQ(clip.seen, (std::vector<InferenceVideoState>{InferenceVideoState::Generating, InferenceVideoState::Ready}));
	}
	// A clip frame that fails draws the source.
	clip.drawsClip = false;
	EXPECT_FLOAT_EQ(renderedRed(), source);
	clip.resetGeneration();
	EXPECT_EQ(clip.generationState(), InferenceVideoState::Idle);
	EXPECT_TRUE(clip.generatedClip().empty());
}

TEST_F(InferenceTemplateTest, AGeneratedClipIsSavedWithTheInstance)
{
	gPainter->clip = "/tmp/generated.mov";
	start<ClipEffect>(EffectKind::Filter);
	effect<ClipEffect>().beginGeneration(0);
	ASSERT_TRUE(waitFor([&]() { return effect<ClipEffect>().generationState() == InferenceVideoState::Ready; }));
	EXPECT_FLOAT_EQ(renderedRed(), 1.0f);

	reopen();
	ClipEffect& clip = effect<ClipEffect>();
	EXPECT_EQ(clip.generationState(), InferenceVideoState::Ready);
	EXPECT_EQ(clip.generatedClip(), std::filesystem::path("/tmp/generated.mov"));
	// Nothing ran, so nothing moved the state.
	EXPECT_TRUE(clip.seen.empty());
	EXPECT_FLOAT_EQ(renderedRed(), 1.0f);

	clip.resetGeneration();
	renderedRed();
	reopen();
	EXPECT_EQ(effect<ClipEffect>().generationState(), InferenceVideoState::Idle);
}

TEST_F(InferenceTemplateTest, ACancelledGenerationIgnoresItsLateResult)
{
	gPainter->clip = "/tmp/late.mov";
	gPainter->hold = true;
	start<ClipEffect>(EffectKind::Filter);
	ClipEffect& clip = effect<ClipEffect>();
	clip.beginGeneration(0);
	EXPECT_EQ(clip.generationState(), InferenceVideoState::Generating);
	clip.beginGeneration(0);
	clip.cancelGeneration();
	EXPECT_EQ(clip.generationState(), InferenceVideoState::Idle);
	gPainter->hold = false;
	ASSERT_TRUE(waitFor([&]() { return gPainter->runs.load() == 1; }));
	std::this_thread::sleep_for(std::chrono::milliseconds(20));
	EXPECT_EQ(clip.generationState(), InferenceVideoState::Idle);
	EXPECT_TRUE(clip.generatedClip().empty());
}

TEST_F(InferenceTemplateTest, AGenerationFailsWithoutAReadyBackendAClipOrASuccessfulRun)
{
	start<ClipEffect>(EffectKind::Filter);
	ClipEffect& clip = effect<ClipEffect>();
	gPainter->ready = false;
	clip.beginGeneration(0);
	EXPECT_EQ(clip.generationState(), InferenceVideoState::Failed);
	EXPECT_EQ(clip.generationError().code(), ErrorCode::MissingHostFeature);
	EXPECT_EQ(gPainter->runs.load(), 0);

	gPainter->ready = true;
	gPainter->fails = true;
	clip.beginGeneration(0);
	ASSERT_TRUE(waitFor([&]() { return clip.generationState() == InferenceVideoState::Failed; }));
	EXPECT_EQ(clip.generationError().code(), ErrorCode::Render);

	gPainter->fails = false;
	gPainter->clip = "https://example.com/remote.mov";
	clip.beginGeneration(0);
	ASSERT_TRUE(waitFor([&]() { return clip.generationState() == InferenceVideoState::Failed && gPainter->runs.load() == 2; }));
	EXPECT_EQ(clip.generationError().code(), ErrorCode::Render);
}

TEST_F(InferenceTemplateTest, AClipGeneratorDrawsItsPlaceholderUntilTheClipIsReady)
{
	gPainter->clip = "/tmp/generated.mov";
	start<ClipGenerator>(EffectKind::Generator);
	ClipGenerator& generator = effect<ClipGenerator>();
	ASSERT_EQ(instance_->clipPreferences(), kOfxStatOK);
	EXPECT_TRUE(instance_->frameVarying());
	EXPECT_EQ(renderedRed(), 0.0f);
	generator.beginGeneration(0);
	ASSERT_TRUE(waitFor([&]() { return generator.generationState() == InferenceVideoState::Ready; }));
	// The base reads no clip frame, so the placeholder stays.
	EXPECT_EQ(renderedRed(), 0.0f);
}
