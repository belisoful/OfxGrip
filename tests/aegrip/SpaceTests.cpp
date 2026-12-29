// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The scene an effect's parameters make, the stage that draws it, and the simulated steps a project keeps.
#include "Panel.hpp"
#include "Rig.hpp"

#include <ofxgrip/adapters/aegrip/features/Space.hpp>
#include <ofxgrip/core/SpaceMath.hpp>

#include <set>

using namespace sample;

namespace {

constexpr ParameterId kFirst = 100;

struct Seen {
	PhysicsBake* bakes{nullptr};
	std::string instanceId;
	std::vector<SceneSnapshot> scenes;
	std::vector<std::vector<long>> steps;
	std::vector<std::optional<double>> starts;
};

/*! Keeps a step for each frame and shows how many there are. */
class Counting final : public SceneEngine {
public:
	explicit Counting(std::shared_ptr<Seen> seen) : seen_(std::move(seen)) {}
	std::string name() const override { return "Counting"; }
	bool installSimulationStore(SimulationStore& store) override
	{
		store_ = &store;
		return true;
	}
	Error render(const ofxgrip::SceneRenderRequest& request) override
	{
		seen_->starts.push_back(request.simulationStart);
		if (store_ != nullptr) {
			store_->invalidateIfSignatureChanged(request.simulation.value_or("none"));
			store_->setTransforms(std::lround(request.time * 100), {{"box", ofxgrip::Float4x4::identity()}});
		}
		return request.destination.copyFrom(request.source);
	}

private:
	std::shared_ptr<Seen> seen_;
	SimulationStore* store_{nullptr};
};

/*! An effect in 3D. */
struct Stage : Effect {
	std::shared_ptr<Seen> seen;
	bool gpu{false};
	bool simulates{false};
	std::optional<double> preroll;
	SpaceStage::Particles particles;
	Space* space{nullptr};
	FloatSliderParam gravity;
	void setup(EffectDescriptor& descriptor) override
	{
		descriptor.name = "Stage";
		descriptor.matchName = "com.example.stage";
		descriptor.category = "Samples";
		descriptor.rendersOnGpu = gpu;
		SpaceOptions options{.firstId = kFirst, .lightCount = 2};
		if (simulates) {
			seen->bakes = &descriptor.add<PhysicsBake>();
			options.bakes = seen->bakes;
			options.simulationPreroll = preroll;
			options.engine = [seen = seen] { return std::make_unique<Counting>(seen); };
			options.simulation = [this](const RenderSnapshot& snapshot) { return std::to_string(snapshot.value(gravity)); };
		}
		space = &descriptor.add<Space>(std::move(options));
	}
	void declareParams(ParamDeclarations& params) override
	{
		gravity = params.floatSlider(1, "Gravity").defaultValue(9.8).range(0, 20).slider(0, 20);
		space->declare(params);
	}
	Error preRender(PreRender& pre) const override { return space->request(pre, kInput); }
	Error render(const RenderFrame& frame) const override
	{
		seen->scenes.push_back(Space::scene(frame.snapshot()));
		seen->instanceId = frame.snapshot().instanceId();
		return space->render(frame, kInput, particles);
	}
};

EffectMaker staged(const std::shared_ptr<Seen>& seen, const std::function<void(Stage&)>& prepare = {})
{
	return [=] {
		auto effect = std::make_unique<Stage>();
		effect->seen = seen;
		if (prepare) {
			prepare(*effect);
		}
		return effect;
	};
}

/*! The host's name of a scene parameter. */
std::string named(const EffectDeclaration& effect, const std::string& key)
{
	for (const ParamSpec& spec : effect.params().specs()) {
		if (spec.key == key) {
			return "p" + std::to_string(spec.id);
		}
	}
	ADD_FAILURE() << "no parameter " << key;
	return {};
}

std::shared_ptr<const EffectDeclaration> declared()
{
	std::vector<Error> problems;
	auto declaration = EffectDeclaration::make(staged(std::make_shared<Seen>()), problems);
	for (const Error& error : problems) {
		ADD_FAILURE() << error.describe();
	}
	return declaration;
}

}  // namespace

TEST(SceneParameters, TheListHasEveryKeyOnceAndNoMoreThanTheMostLights)
{
	std::set<std::string> keys;
	for (const SceneParameter& each : sceneParameters(20)) {
		EXPECT_TRUE(keys.insert(each.key).second) << each.key;
	}
	EXPECT_EQ(sceneParameters(2).size(), 11u + 2 * 12u);
	EXPECT_EQ(keys.count("light8Falloff"), 1u);
	EXPECT_EQ(keys.count("light9Kind"), 0u);
	EXPECT_EQ(Space::parameterCount(0), 13) << "AEGrip's identifiers, with the composition's checkbox";
	EXPECT_EQ(Space::parameterCount(1) - Space::parameterCount(0), 13);
	const auto effect = declared();
	ASSERT_NE(effect, nullptr);
	EXPECT_EQ(effect->params().find(kFirst), nullptr) << "the composition's checkbox is left out";
	EXPECT_EQ(named(*effect, "cameraPositionX"), "p103");
}

TEST(SpaceFeature, TheFirstCameraFramesTheLayer)
{
	const auto seen = std::make_shared<Seen>();
	EffectRig rig(staged(seen));
	rig.instance->setInput("Source", places());
	ASSERT_EQ(rig.instance->clipPreferences(), kOfxStatOK);
	EXPECT_TRUE(rig.instance->frameVarying());
	const mini::RenderResult result = rig.instance->render({});
	ASSERT_TRUE(result.ok());
	for (const auto& [x, y] : {std::pair{0, 0}, std::pair{40, 3}, std::pair{63, 31}}) {
		expectPixel(result, x, y, {static_cast<float>(x) / 128, static_cast<float>(y) / 128, 0.125f, 0.5f}, 2e-3f);
	}
	mini::RenderRequest tiles;
	tiles.tileSize = 16;
	expectPixel(rig.instance->render(tiles), 40, 20, {40.0f / 128, 20.0f / 128, 0.125f, 0.5f}, 2e-3f);
}

TEST(SpaceFeature, TheSceneFollowsTheAnimatedParameters)
{
	const auto effect = declared();
	const auto seen = std::make_shared<Seen>();
	EffectRig rig(staged(seen));
	const std::string z = named(*effect, "cameraPositionZ");
	const std::string kind = named(*effect, "light2Kind");
	rig.instance->setParam(z, {4}, 0, true);
	rig.instance->setParam(z, {8}, 4, true);
	EXPECT_EQ(rig.instance->param(named(*effect, "light2Color"))->props().getInt(kOfxParamPropSecret), 1) << "the light is off";
	rig.instance->setParam(kind, {4});
	ASSERT_EQ(rig.instance->instanceChanged(kind), kOfxStatOK);
	EXPECT_EQ(rig.instance->param(named(*effect, "light2Color"))->props().getInt(kOfxParamPropSecret), 0);
	mini::RenderRequest request;
	request.time = 2;
	const mini::RenderResult result = rig.instance->render(request);
	ASSERT_TRUE(result.ok());
	expectPixel(result, 1, 1, {0, 0, 0, 0});
	ASSERT_FALSE(seen->scenes.empty());
	const SceneSnapshot& scene = seen->scenes.back();
	EXPECT_NEAR(scene.camera.cameraToWorld.translationPart().z, 6, 1e-4);
	ASSERT_TRUE(scene.previousCamera && scene.nextCamera);
	EXPECT_LT(scene.previousCamera->translationPart().z, 6);
	EXPECT_GT(scene.nextCamera->translationPart().z, 6);
	ASSERT_EQ(scene.lights.size(), 1u) << "the first light is off";
	EXPECT_EQ(scene.lights[0].kind, ofxgrip::LightKind::Spot);
	EXPECT_EQ(scene.lights[0].coneAngle, 45);
}

TEST(SpaceFeature, ParticlesDrawOnEveryDevice)
{
	const auto seen = std::make_shared<Seen>();
	EffectRig rig(staged(seen, [](Stage& stage) {
		              stage.gpu = true;
		              stage.particles = [](const SceneSnapshot&, std::vector<ParticleSprite>& out) {
			              ParticleSprite dot;
			              dot.position = {0, 0, 0.2f};
			              dot.size = 0.5f;
			              dot.color = {0, 1, 0, 1};
			              out.push_back(dot);
			              return Error::none();
		              };
	              }),
	              ofxgrip::testing::gpuHost());
	rig.instance->setInput("Source", places());
	int apis = 0;
	ofxgrip::testing::onEveryApi(*rig.instance, [&](const mini::RenderResult& result) {
		++apis;
		expectPixel(result, 32, 16, {0, 1, 0, 1}, 2e-3f);
		expectPixel(result, 2, 3, {2.0f / 128, 3.0f / 128, 0.125f, 0.5f}, 2e-3f);
	});
#if defined(__APPLE__)
	EXPECT_GE(apis, 2) << "the CPU and Metal";
#endif
}

TEST(SpaceFeature, TheProjectKeepsTheStepsOfTheEnginesSimulation)
{
	const auto seen = std::make_shared<Seen>();
	EffectRig rig(staged(seen, [](Stage& stage) { stage.simulates = true; }));
	ASSERT_TRUE(rig.instance->render({}).ok());
	mini::RenderRequest later;
	later.time = 12;
	ASSERT_TRUE(rig.instance->render(later).ok());
	const auto steps = [&] { return seen->bakes->bake(seen->instanceId)->steps(); };
	EXPECT_EQ(steps().size(), 2u);
	rig.reopen();
	ASSERT_TRUE(rig.instance->render(later).ok());
	EXPECT_TRUE(seen->bakes->bake(seen->instanceId)->loadedFromDocument());
	EXPECT_EQ(steps().size(), 2u);
	rig.instance->setParam("p1", {1.6});
	ASSERT_TRUE(rig.instance->render(later).ok());
	EXPECT_EQ(steps().size(), 1u) << "another simulation drops the kept steps";
	EXPECT_TRUE(seen->bakes->bake("nobody")->steps().empty());
}

TEST(SpaceFeature, TheSimulationStartsAtTheSourcesFirstFrameWhenAsked)
{
	for (const std::optional<double> preroll : {std::optional<double>(), std::optional<double>(1.5)}) {
		const auto seen = std::make_shared<Seen>();
		EffectRig rig(staged(seen, [&](Stage& stage) {
			stage.simulates = true;
			stage.preroll = preroll;
		}));
		ASSERT_TRUE(rig.instance->render({}).ok());
		ASSERT_EQ(seen->starts.size(), 1u);
		EXPECT_EQ(seen->starts[0], preroll ? std::optional<double>(-1.5) : std::nullopt);
	}
}

TEST(SpaceFeature, ADuplicateKeepsTheStepsOfItsOwn)
{
	const auto seen = std::make_shared<Seen>();
	EffectRig rig(staged(seen, [](Stage& stage) { stage.simulates = true; }));
	ASSERT_TRUE(rig.instance->render({}).ok());
	rig.instance->prepareToSave();
	std::unique_ptr<mini::Instance> source = std::move(rig.instance);
	rig.open([&](mini::ParamSet& params) { source->copySavedTo(params); });
	const std::string shared = seen->instanceId;
	const std::shared_ptr<SimulationBake> held = seen->bakes->bake(shared);
	source.reset();
	EXPECT_EQ(held->steps().size(), 1u) << "a render that holds the steps outlives their effect";
	ASSERT_TRUE(rig.instance->render({}).ok());
	EXPECT_EQ(seen->instanceId, shared);
	EXPECT_NE(seen->bakes->bake(shared), held);
	EXPECT_EQ(seen->bakes->bake(shared)->steps().size(), 1u);
}
