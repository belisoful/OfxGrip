// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Frames through a model, and the life of a generated clip, through the mini host.
#include "../TestEnvironment.hpp"
#include "Panel.hpp"
#include "Rig.hpp"

#include <ofxgrip/adapters/aegrip/features/Inference.hpp>

#include <atomic>
#include <filesystem>
#include <future>
#include <mutex>
#include <thread>

using namespace sample;

namespace {

/*! Copies its image, counts its runs, and waits at a gate. */
class Model final : public InferenceBackend {
public:
	bool isReady() const noexcept override { return ready; }
	std::string identifier() const override { return "model"; }
	Error run(const InferenceRequest& request, InferenceResult& result) override
	{
		++runs;
		if (gate.valid()) {
			gate.wait();
		}
		if (failure) {
			return failure;
		}
		if (!clip.empty()) {
			result.outputs["video"] = InferenceItem(Value(clip));
			return Error::none();
		}
		if (const auto image = request.inputs.find("image"); image != request.inputs.end()) {
			const ofxgrip::ImageView view = image->second.image->view();
			bounds = view.desc.bounds;
			std::memcpy(first.data(), view.pixel(0, 0), sizeof first);
			result.outputs["image"] = image->second;
		}
		return Error::none();
	}
	std::atomic<bool> ready{true};
	std::atomic<int> runs{0};
	Error failure;
	std::string clip;
	std::shared_future<void> gate;
	RectI bounds;
	std::array<float, 4> first{};
};

class Paths final : public PathService {
public:
	std::filesystem::path cacheDirectory() override { return ::testing::TempDir() + "ofxgrip-aegrip-inference-" + ofxgrip::testing::currentTestTag(); }
	std::filesystem::path userSupportDirectory() override { return cacheDirectory(); }
	std::filesystem::path logDirectory() override { return cacheDirectory(); }
};

/*! An effect whose input goes through a model. */
struct Through : Effect {
	std::shared_ptr<Model> model;
	InferenceSettings settings;
	Inference* inference{nullptr};
	FloatSliderParam strength;
	void setup(EffectDescriptor& descriptor) override
	{
		descriptor.name = "Through";
		descriptor.matchName = "com.example.through";
		descriptor.category = "Samples";
		inference = &descriptor.add<Inference>(std::make_shared<Paths>(), settings);
	}
	void declareParams(ParamDeclarations& params) override { strength = params.floatSlider(1, "Strength"); }
	Error preRender(PreRender& pre) const override
	{
		Inference::request(pre, kInput);
		return Error::none();
	}
	Error render(const RenderFrame& frame) const override { return inference->render(frame, {.backend = model, .source = kInput, .parameters = {{"strength", Value(frame.value(strength))}}}); }
};

EffectMaker through(const std::shared_ptr<Model>& model, InferenceSettings settings = {})
{
	return [=] {
		auto effect = std::make_unique<Through>();
		effect->model = model;
		effect->settings = settings;
		return effect;
	};
}

/*! An effect that draws how long the name of its clip's file is. */
struct Maker : Effect {
	std::shared_ptr<Model> model;
	GeneratedClips::Observer observer;
	ButtonParam go;
	ButtonParam drop;
	GeneratedClips* clips{nullptr};
	std::shared_ptr<GeneratedClips*> out;
	void setup(EffectDescriptor& descriptor) override
	{
		descriptor.name = "Maker";
		descriptor.matchName = "com.example.maker";
		descriptor.category = "Samples";
		*out = clips = &descriptor.add<GeneratedClips>(observer);
	}
	void declareParams(ParamDeclarations& params) override
	{
		go = params.button(1, "Go");
		drop = params.button(2, "Drop");
	}
	Error paramChanged(ParamChange& change) const override
	{
		if (change.is(drop)) {
			return clips->reset(change);
		}
		return clips->begin(change, model, [] { return InferenceRequest{}; });
	}
	Error render(const RenderFrame& frame) const override
	{
		const float level = static_cast<float>(GeneratedClips::file(frame.snapshot()).string().size()) / 100;
		return frame.forEachPixel([level](int, int) { return PixelF{level, 0, 0, 1}; });
	}
};

}  // namespace

TEST(InferenceFeature, TheModelReadsPremultipliedColorAndTheFrameShowsItsImage)
{
	const auto model = std::make_shared<Model>();
	EffectRig rig(through(model));
	rig.instance->setInput("Source", places());
	for (const ofxgrip::BitDepth depth : {ofxgrip::BitDepth::Float, ofxgrip::BitDepth::UInt8}) {
		mini::RenderRequest request;
		request.depth = depth;
		const mini::RenderResult result = rig.instance->render(request);
		ASSERT_TRUE(result.ok());
		expectPixel(result, 40, 3, {40.0f / 128, 3.0f / 128, 0.125f, 0.5f}, 0.01f);
		expectPixel(result, 63, 31, {63.0f / 128, 31.0f / 128, 0.125f, 0.5f}, 0.01f);
	}
	EXPECT_NEAR(model->first[2], 0.125f, 0.01f) << "the color is multiplied by the alpha";
	EXPECT_NEAR(model->first[3], 0.5f, 0.01f);
}

TEST(InferenceFeature, AnOutputServesTheFrameUntilItsInputsChange)
{
	const auto model = std::make_shared<Model>();
	EffectRig rig(through(model));
	ASSERT_TRUE(rig.instance->render({}).ok());
	ASSERT_TRUE(rig.instance->render({}).ok());
	EXPECT_EQ(model->runs, 1);
	rig.instance->setInput("Source", places());
	expectPixel(rig.instance->render({}), 40, 3, {40.0f / 128, 3.0f / 128, 0.125f, 0.5f});
	EXPECT_EQ(model->runs, 2);
	rig.instance->setParam("p1", {0.5});
	ASSERT_TRUE(rig.instance->render({}).ok());
	EXPECT_EQ(model->runs, 3);
}

TEST(InferenceFeature, ATileComesFromTheWholeOutput)
{
	const auto model = std::make_shared<Model>();
	EffectRig rig(through(model));
	rig.instance->setInput("Source", places());
	mini::RenderRequest request;
	request.tileSize = 16;
	const mini::RenderResult result = rig.instance->render(request);
	ASSERT_TRUE(result.ok());
	for (const auto& [x, y] : {std::pair{0, 0}, std::pair{17, 5}, std::pair{63, 31}}) {
		expectPixel(result, x, y, {static_cast<float>(x) / 128, static_cast<float>(y) / 128, 0.125f, 0.5f});
	}
	EXPECT_EQ(model->bounds, (RectI{0, 0, kWide, kHigh}));
	EXPECT_EQ(model->runs, 1);
}

TEST(InferenceFeature, WhileTheModelLoadsTheFrameShowsItsSource)
{
	const auto model = std::make_shared<Model>();
	model->ready = false;
	EffectRig rig(through(model));
	rig.instance->setInput("Source", places());
	expectPixel(rig.instance->render({}), 40, 3, {40.0f / 128, 3.0f / 128, 0.125f, 0.5f});
	EXPECT_EQ(model->runs, 0);
	model->ready = true;
	model->failure = Error::make(ErrorCode::Failed, "No memory");
	EXPECT_FALSE(rig.instance->render({}).ok());
}

TEST(InferenceFeature, TheDiskKeepsAnOutputForTheNextProcess)
{
	std::filesystem::remove_all(Paths().cacheDirectory());
	const auto model = std::make_shared<Model>();
	for (int process = 0; process < 2; ++process) {
		EffectRig rig(through(model, {.diskCacheLimit = 1 << 20}));
		rig.instance->setInput("Source", places());
		expectPixel(rig.instance->render({}), 40, 3, {40.0f / 128, 3.0f / 128, 0.125f, 0.5f});
	}
	EXPECT_EQ(model->runs, 1);
	std::filesystem::remove_all(Paths().cacheDirectory());
}

TEST(GeneratedClipsFeature, AFinishedClipShowsAndIsSavedWithTheProject)
{
	const auto model = std::make_shared<Model>();
	model->clip = "/tmp/one.mov";
	std::promise<void> open;
	model->gate = open.get_future().share();
	auto clips = std::make_shared<GeneratedClips*>(nullptr);
	std::mutex guard;
	std::vector<std::pair<std::string, InferenceClipState>> moves;
	EffectRig rig([&] {
		auto effect = std::make_unique<Maker>();
		effect->model = model;
		effect->out = clips;
		effect->observer = [&](const std::string& id, InferenceClipState state) {
			const std::lock_guard lock(guard);
			moves.emplace_back(id, state);
		};
		return effect;
	});
	ASSERT_EQ(rig.instance->clipPreferences(), kOfxStatOK);
	EXPECT_TRUE(rig.instance->frameVarying());
	ASSERT_EQ(rig.instance->instanceChanged("p1"), kOfxStatOK);
	expectPixel(rig.instance->render({}), 5, 5, {0, 0, 0, 1});
	open.set_value();
	std::string id;
	{
		const std::lock_guard lock(guard);
		ASSERT_FALSE(moves.empty());
		id = moves.front().first;
	}
	const std::shared_ptr<InferenceClip> clip = (*clips)->clip(id);
	ASSERT_NE(clip, nullptr);
	while (clip->state() == InferenceClipState::Generating) {
		std::this_thread::yield();
	}
	expectPixel(rig.instance->render({}), 5, 5, {0.12f, 0, 0, 1});
	rig.reopen();
	expectPixel(rig.instance->render({}), 5, 5, {0.12f, 0, 0, 1});
	ASSERT_EQ(rig.instance->instanceChanged("p2"), kOfxStatOK);
	expectPixel(rig.instance->render({}), 5, 5, {0, 0, 0, 1});
	rig.reopen();
	expectPixel(rig.instance->render({}), 5, 5, {0, 0, 0, 1});
	EXPECT_EQ((*clips)->clip("nobody"), nullptr);
	const std::lock_guard lock(guard);
	ASSERT_GE(moves.size(), 2u);
	EXPECT_EQ(moves[0], std::pair(id, InferenceClipState::Generating));
	EXPECT_EQ(moves[1], std::pair(id, InferenceClipState::Ready));
}
