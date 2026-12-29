// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SpaceEffect.hpp
	@brief The base of a 3D Space effect on OpenFX: the scene parameters, the particles, and the
	       scene kernel's render on the frame's backend.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripSpaceEffect` with the kernel renderer as
	its engine. The factory appends the camera and light parameters (`addSceneParameters`), so
	`SceneCapture` captures the scene into every render snapshot. The factory declares each GPU
	path on which the scene kernel has a build and this machine loads it.

	A render reads the scene from the snapshot, asks the subclass for the frame's particles in
	`buildParticles`, and draws the source layer and the particles with `renderSceneKernel`. A
	factory with a scene engine maker (`setSceneEngineMaker`) gives each instance its own engine,
	such as the SceneKit engine with a content hook: FxGrip's `FxGripSceneKitEffect`. The engine
	then draws every frame on the CPU, and the factory declares CPU frames only. A
	subclass keeps its simulations in the instance's emitters (`emitter`), whose particles are a
	function of the setup and the frame alone, so frames render in any order and on any thread.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/adapters/fxgrip/Effect.hpp>
#include <ofxgrip/ofx/archetypes/SpaceStage.hpp>

#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

using ofxgrip::SceneEngineMaker;

/*! The effect. Introduced in OfxGrip 0.5.0. */
class SpaceEffect : public Effect {
public:
	/*! Draws the scene. */
	Error render(RenderContext& context) override;
	/*! Asks for all of the source: a camera can show any part of it in any tile. */
	Error onRegionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot, std::map<std::string, RectD>& regions, bool& handled) override;
	/*! Appends the particles to draw at the render's frame, in world space. Runs on render
	    threads. The default draws none. */
	virtual Error buildParticles(const RenderContext& context, const SceneSnapshot& scene, std::vector<ParticleSprite>& out);

	/*! Names the simulation of a frame: what its steps follow from beyond the time, such as a gravity slider.
	    Another name drops the steps the engine keeps. The default names none, and the steps stay. */
	virtual std::optional<std::string> simulationSignature(const RenderSnapshot& snapshot) const { (void)snapshot; return std::nullopt; }

	/*! Whether the source layer is drawn as a plane. FxGrip's `rendersSourceLayerPlane`. */
	bool rendersSourceLayerPlane() const noexcept { return stage_.drawsLayer(); }
	void setRendersSourceLayerPlane(bool draws) noexcept { stage_.setDrawsLayer(draws); }

	/*! Whether the engine's simulation starts at the first frame of the effect's input, less
	    `simulationPreroll` seconds. The default takes the engine's own start, an absolute time. Set both
	    where the effect is made. Introduced in OfxGrip 0.5.0. */
	bool simulationStartsAtInput() const noexcept { return stage_.simulationPreroll().has_value(); }
	void setSimulationStartsAtInput(bool starts) noexcept { stage_.setSimulationPreroll(starts ? std::optional<double>(preroll_) : std::nullopt); }
	double simulationPreroll() const noexcept { return preroll_; }
	void setSimulationPreroll(double seconds) noexcept
	{
		preroll_ = seconds;
		setSimulationStartsAtInput(simulationStartsAtInput());
	}

	/*! The instance's emitter at `index`, made on first use. Safe on render threads. */
	ParticleEmitter& emitter(std::size_t index = 0) { return stage_.emitter(index); }

	/*! The render's time in seconds: the frame over the frame rate. */
	static double renderSeconds(const RenderContext& context) noexcept { return SpaceStage::seconds(context.snapshot); }

	/*! The backend that renders CPU frames; `None` is the CPU backend. Set by the factory. */
	GpuApi cpuAccelerator() const noexcept { return stage_.cpuAccelerator(); }
	void setCpuAccelerator(GpuApi api) noexcept { stage_.setCpuAccelerator(api); }

	/*! The engine that draws this instance's frames on the CPU in place of the scene kernel, or
	    null. Set by the factory. */
	SceneEngine* sceneEngine() const noexcept { return stage_.engine(); }
	void setSceneEngine(std::unique_ptr<SceneEngine> engine) noexcept { stage_.setEngine(std::move(engine)); }

private:
	SpaceStage stage_;
	double preroll_{0};
};

/*! The factory. Introduced in OfxGrip 0.5.0. */
class SpaceEffectFactory : public EffectFactory {
public:
	/*! `base` carries the identity, version, clips, and the effect's own parameters. The scene
	    parameters take `sceneParameterCount(lightCount)` IDs from `firstSceneId`. */
	SpaceEffectFactory(EffectManifest base, ParameterId firstSceneId, unsigned lightCount);
	const EffectManifest& manifest() const override { return manifest_; }
	/*! The manifest assembly's failure, if any. */
	const Error& error() const noexcept { return error_; }
	/*! The backend that renders CPU frames, as `KernelEffectFactory::setCpuAccelerator`
	    describes. The environment variable `OFXGRIP_KERNEL_ACCELERATOR` overrides it at load. */
	void setCpuAccelerator(GpuApi api) noexcept { cpuAccelerator_ = api; }
	GpuApi cpuAccelerator() const noexcept { return cpuAccelerator_; }
	/*! Gives every instance an engine from `maker` and declares CPU frames only. Call it before
	    the host describes the plug-in. */
	void setSceneEngineMaker(SceneEngineMaker maker);
	void onLoad(const HostProfile& profile, LogService& log) override;

protected:
	/*! Hands a fresh instance the factory's settings. Subclasses call it from `create`. */
	std::unique_ptr<Effect> finish(std::unique_ptr<SpaceEffect> effect);

private:
	EffectManifest manifest_;
	Error error_;
	GpuApi cpuAccelerator_{GpuApi::None};
	SceneEngineMaker sceneEngineMaker_;
};

/*! A factory that default-constructs a Space effect class. Introduced in OfxGrip 0.5.0. */
template <typename E>
class SpaceEffectFactoryFor final : public SpaceEffectFactory {
public:
	SpaceEffectFactoryFor(EffectManifest base, ParameterId firstSceneId, unsigned lightCount)
	: SpaceEffectFactory(std::move(base), firstSceneId, lightCount)
	{
	}
	std::unique_ptr<Effect> create() override { return finish(std::make_unique<E>()); }
};

OFXGRIP_FXGRIP_NAMESPACE_END
