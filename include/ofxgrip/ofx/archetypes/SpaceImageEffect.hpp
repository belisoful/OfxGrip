// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SpaceImageEffect.hpp
	@brief The base of a 3D effect: a camera and lights as parameters, the source as a plane, and
	       particles.

	Introduced in OfxGrip 0.5.0. The effect runs in the Filter and the General context. A frame without
	a source still has its particles.

	The scene kernel draws the frame on the CPU, on Metal, on CUDA, and on OpenCL. An effect with an
	engine of its own, such as the one `makeSceneKitEngine` makes, draws CPU frames. An emitter's particles follow
	from its setup and the frame alone, so frames render in any order and on any thread.
*/
#pragma once

#include <ofxgrip/ofx/archetypes/SpaceStage.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <memory>
#include <optional>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

class SpaceImageEffect : public ImageEffect {
public:
	/*! Each light has a group of parameters. There are at most `kMaximumSceneLightParameters`. */
	explicit SpaceImageEffect(unsigned lightCount = 1) : lightCount_(lightCount) {}

	void describe(EffectDescriptor& effect) final;
	void describeInContext(ContextDescriptor& context) final;
	Error render(RenderFrame& frame) override;
	/*! All of the source: a camera can show any part of it in any tile. */
	std::optional<ClipRegions> regionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot) override;

protected:
	/*! Fills in the rest of the effect descriptor. It may change what the base set. */
	virtual void configure(EffectDescriptor& effect) = 0;
	/*! Declares the effect's own parameters. The camera and the lights follow them. */
	virtual void declare(ContextDescriptor& context) { (void)context; }
	/*! Appends the particles of the frame, in world space. Runs on render threads. */
	virtual Error particles(const RenderFrame& frame, const SceneSnapshot& scene, std::vector<ParticleSprite>& out);
	/*! Names the simulation of a frame: what its steps follow from beyond the time, such as a gravity slider.
	    Another name drops the steps the engine keeps. The default names none, and the steps stay. */
	virtual std::optional<std::string> simulationSignature(const RenderSnapshot& snapshot) const { (void)snapshot; return std::nullopt; }
	/*! Makes the instance's engine. Null keeps the scene kernel. */
	virtual std::unique_ptr<SceneEngine> makeEngine() const { return nullptr; }
	/*! Whether `makeEngine` makes one. The effect then declares CPU frames only. */
	virtual bool hasEngine() const { return false; }
	/*! The backend for CPU frames (`openCpuAccelerator`). */
	virtual GpuApi cpuAccelerator() const { return GpuApi::None; }
	SpaceStage& stage() noexcept { return stage_; }

private:
	unsigned lightCount_;
	SpaceStage stage_;
};

OFXGRIP_NAMESPACE_END
