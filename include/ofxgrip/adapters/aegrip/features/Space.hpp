// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Space.hpp
	@brief The feature for an effect in 3D: a camera and lights, the layer as a plane, and particles.

	Introduced in OfxGrip 0.5.0. The effect places the scene's parameters among its own, and hands its two
	render hooks over:

		void setup(EffectDescriptor& d) override { space_ = &d.add<Space>(SpaceOptions{.firstId = 100, .lightCount = 2}); }
		void declareParams(ParamDeclarations& params) override { space_->declare(params); }
		Error preRender(PreRender& pre) const override { return space_->request(pre, kInput); }
		Error render(const RenderFrame& frame) const override
		{
			return space_->render(frame, kInput, [&](const SceneSnapshot&, std::vector<ParticleSprite>& out) {
				space_->stage(frame)->emitter().appendSpritesAt(fountain(), frame.info().time.seconds(), Float4x4::identity(), out);
				return Error::none();
			});
		}

	`SceneReading` lists the parameters, and OfxGrip's `SpaceStage` draws. The output is the layer's own
	rectangle. An effect whose descriptor states `rendersOnGpu` draws on each GPU that has the scene kernel.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/EffectFeature.hpp>
#include <ofxgrip/adapters/aegrip/RenderFrame.hpp>
#include <ofxgrip/adapters/aegrip/features/SceneReading.hpp>
#include <ofxgrip/adapters/aegrip/features/SimulationBake.hpp>
#include <ofxgrip/adapters/aegrip/features/Visibility.hpp>
#include <ofxgrip/ofx/archetypes/SpaceStage.hpp>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

using ofxgrip::SceneEngineMaker;
using ofxgrip::SpaceStage;

/*! What a `Space` is made with. */
struct SpaceOptions {
	/*! The parameters take `Space::parameterCount` disk IDs from here. */
	ParameterId firstId{kParameterIdNone};
	/*! At most `kMaximumSceneLightParameters`. Another number moves no parameter's ID. */
	unsigned lightCount{1};
	/*! Whether the source is drawn as a plane. */
	bool drawsLayer{true};
	/*! Makes an engine that draws in place of the scene kernel. The effect then renders on the CPU. */
	SceneEngineMaker engine{};
	/*! Keeps the steps of the engine's simulation. The effect adds it itself, before the `Space`. */
	const PhysicsBake* bakes{nullptr};
	/*! Names the simulation of a frame: what its steps follow from beyond the time, such as a gravity slider.
	    Another name drops the kept steps. Without the function every frame belongs to one simulation. */
	std::function<std::string(const RenderSnapshot& snapshot)> simulation{};
	/*! Starts the engine's simulation at the source's first frame, this many seconds earlier. Without it the
	    engine's own start holds. */
	std::optional<double> simulationPreroll{};
};

/*! The feature. */
class Space final : public EffectFeature {
public:
	explicit Space(SpaceOptions options);
	~Space() override;

	/*! The number of disk IDs the parameters take. */
	static ParameterId parameterCount(unsigned lightCount);
	/*! Declares the parameters. The effect calls it once, in `declareParams`. */
	void declare(ParamDeclarations& params);

	int priority() const noexcept override { return Visibility::kPriority; }
	void setup(EffectDescriptor& descriptor) override;
	void paramsDeclared(ParamDeclarations& params) override { visibility_.paramsDeclared(params); }
	Error updateParamsUI(ParamAppearance& params, const Instance& instance) const override { return visibility_.updateParamsUI(params, instance); }

	/*! Requests all of a layer, states the output, and keeps the scene for the render. Without a layer the
	    scene has its particles alone. */
	Error request(PreRender& pre, std::optional<LayerRequest> source) const;
	/*! Draws the scene that `request` kept. */
	Error render(const RenderFrame& frame, std::optional<LayerRequest> source, const SpaceStage::Particles& particles = {}) const;
	/*! The scene that `request` kept. */
	static const SceneSnapshot& scene(const RenderSnapshot& snapshot) { return snapshot.kept<SceneSnapshot>(); }
	/*! What belongs to the applied effect of a render. */
	std::shared_ptr<SpaceStage> stage(const RenderFrame& frame) const { return stage(frame.snapshot().instanceId()); }
	/*! An identifier that no applied effect has gets a stage without an engine. */
	std::shared_ptr<SpaceStage> stage(const std::string& instanceId) const;

private:
	class Keeper;
	struct Applied;
	SpaceOptions options_;
	std::vector<SceneParameter> list_;
	std::map<std::string, ParameterId, std::less<>> ids_;
	Visibility visibility_;
	std::unique_ptr<Applied> applied_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
