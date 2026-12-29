// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SpaceStage.hpp
	@brief What an instance needs to draw a 3D scene: the simulations, and the kernel or the engine
	       that renders.

	Introduced in OfxGrip 0.5.0. `SpaceImageEffect` stands on it. The scene is the one `SceneCapture`
	put into the snapshot.
*/
#pragma once

#include <ofxgrip/core/ParticleEmitter.hpp>
#include <ofxgrip/core/Scene.hpp>
#include <ofxgrip/core/SceneEngine.hpp>
#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/gpu/KernelScene.hpp>
#include <ofxgrip/ofx/effect/RenderFrame.hpp>

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! Makes one instance's scene engine. Null keeps the instance on the scene kernel. */
using SceneEngineMaker = std::function<std::unique_ptr<SceneEngine>()>;

class SpaceStage {
public:
	/*! Appends the particles of a frame, in world space. */
	using Particles = std::function<Error(const SceneSnapshot& scene, std::vector<ParticleSprite>& out)>;
	/*! Draws the source layer and the particles. `simulation` names the frame's simulation for an engine
	    that keeps steps (`SceneRenderRequest::simulation`). */
	Error render(RenderFrame& frame, LogService& log, const Particles& particles, std::optional<std::string> simulation = std::nullopt);

	/*! Whether the source is drawn as a plane. */
	bool drawsLayer() const noexcept { return drawsLayer_; }
	void setDrawsLayer(bool draws) noexcept { drawsLayer_ = draws; }
	/*! The instance's emitter at `index`, made on first use. Safe on render threads. */
	ParticleEmitter& emitter(std::size_t index = 0);
	/*! The backend for a CPU frame. `None` is the CPU backend. */
	GpuApi cpuAccelerator() const noexcept { return cpuAccelerator_; }
	void setCpuAccelerator(GpuApi api) noexcept { cpuAccelerator_ = api; }
	/*! The engine that draws the frames, on the CPU, in place of the scene kernel. */
	SceneEngine* engine() const noexcept { return engine_.get(); }
	void setEngine(std::unique_ptr<SceneEngine> engine) noexcept { engine_ = std::move(engine); }

	/*! Starts the engine's simulation at the first frame of the effect's source (`sourceStart`), `preroll`
	    seconds earlier, so that snow already falls in that frame. Without it the engine's own start holds.
	    FxGrip's `simulationStartsAtInput` and `simulationPreroll`. */
	void startSimulationAtSource(double preroll = 0) noexcept { preroll_ = preroll; }
	/*! The seconds before the source's first frame, or nothing for the engine's own start. */
	std::optional<double> simulationPreroll() const noexcept { return preroll_; }
	void setSimulationPreroll(std::optional<double> preroll) noexcept { preroll_ = preroll; }

	/*! The frame over the frame rate. */
	static double seconds(const RenderSnapshot& snapshot) noexcept;
	/*! The first frame of the source in the seconds of `seconds`. An effect without a source takes the first
	    frame of its output. Nothing when the host states no start. */
	static std::optional<double> sourceStart(const RenderSnapshot& snapshot) noexcept;
	/*! Whether this machine runs the scene kernel on a GPU. The log gets the reason for a no. */
	static bool runsOn(GpuApi api, LogService* log);

private:
	Error renderWithEngine(RenderFrame& frame, const SceneSnapshot& scene, const Particles& particles, std::optional<std::string> simulation);
	bool drawsLayer_{true};
	std::optional<double> preroll_;
	std::unique_ptr<SceneEngine> engine_;
	GpuApi cpuAccelerator_{GpuApi::None};
	std::mutex emittersMutex_;
	std::map<std::size_t, std::unique_ptr<ParticleEmitter>> emitters_;
};

OFXGRIP_NAMESPACE_END
