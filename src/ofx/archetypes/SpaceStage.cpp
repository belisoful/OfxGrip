// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/archetypes/SpaceStage.hpp>
#include <ofxgrip/ofx/api/Names.hpp>

#include <ofxgrip/ofx/features/SceneCapture.hpp>

#include <limits>
#include <string>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

ParticleEmitter& SpaceStage::emitter(std::size_t index)
{
	std::lock_guard lock(emittersMutex_);
	std::unique_ptr<ParticleEmitter>& slot = emitters_[index];
	if (!slot) {
		slot = std::make_unique<ParticleEmitter>();
	}
	return *slot;
}

double SpaceStage::seconds(const RenderSnapshot& snapshot) noexcept
{
	const RenderInfo& info = snapshot.info();
	return info.frameRate > 0 ? info.time / info.frameRate : info.time;
}

std::optional<double> SpaceStage::sourceStart(const RenderSnapshot& snapshot) noexcept
{
	const RenderInfo& info = snapshot.info();
	for (const char* name : {kClipSource, kClipOutput}) {
		const ClipTiming* timing = info.clip(name);
		// A clip without an end has the smallest integer as its first frame.
		if (timing != nullptr && timing->connected && timing->first > static_cast<Time>(std::numeric_limits<int>::min())) {
			return info.frameRate > 0 ? timing->first / info.frameRate : timing->first;
		}
	}
	return std::nullopt;
}

bool SpaceStage::runsOn(GpuApi api, LogService* log)
{
	const KernelBackend* backend = KernelEngine::shared().backend(api);
	const KernelImplementation* implementation = sceneKernelImplementation(api);
	const bool runs = backend != nullptr && backend->available() && implementation != nullptr && backend->accepts(*implementation);
	if (!runs && log != nullptr) {
		const std::string name(toString(api));
		log->info("The scene kernel does not run on " + name + " on this machine, so the effect declares no " + name + " render");
	}
	return runs;
}

Error SpaceStage::renderWithEngine(RenderFrame& frame, const SceneSnapshot& scene, const Particles& particles, std::optional<std::string> simulation)
{
	if (frame.outputIsGpu()) {
		return Error::make(ErrorCode::Unsupported, "A scene engine draws CPU frames only");
	}
	SceneRenderRequest request;
	request.scene = scene;
	if (Error e = particles(scene, request.particles)) {
		return e;
	}
	request.drawsLayer = drawsLayer_;
	if (const InputImage* source = frame.source(); source != nullptr && source->connected && !source->isGpu()) {
		request.source = source->view;
	}
	request.destination = frame.output;
	request.time = seconds(frame.snapshot);
	request.simulation = std::move(simulation);
	if (preroll_) {
		if (const std::optional<double> start = sourceStart(frame.snapshot)) {
			request.simulationStart = *start - *preroll_;
		}
	}
	return engine_->render(request);
}

Error SpaceStage::render(RenderFrame& frame, LogService& log, const Particles& particles, std::optional<std::string> simulation)
{
	const SceneSnapshot scene = sceneFrom(frame.snapshot).value_or(SceneSnapshot{});
	if (engine_) {
		return renderWithEngine(frame, scene, particles, std::move(simulation));
	}
	KernelSceneRequest request;
	request.scene = scene;
	if (Error e = particles(scene, request.particles)) {
		return e;
	}
	request.drawsLayer = drawsLayer_;
	if (const InputImage* source = frame.source(); source != nullptr && source->connected) {
		request.source.connected = true;
		if (source->isGpu()) {
			request.source.gpu = source->gpu;
		} else {
			request.source.cpu = source->view;
		}
	}
	request.destination.connected = true;
	if (frame.outputIsGpu()) {
		request.destination.gpu = frame.outputGpu;
	} else {
		request.destination.cpu = frame.output;
	}
	request.window = frame.args.renderWindow;
	request.threading = &frame.threading();
	request.abort = [&frame]() { return frame.abortRequested(); };

	if (!frame.outputIsGpu() && cpuAccelerator_ != GpuApi::None) {
		const KernelBackend* backend = KernelEngine::shared().backend(cpuAccelerator_);
		if (hasSceneKernelBuild(cpuAccelerator_) && backend != nullptr && backend->available()) {
			request.accelerator = cpuAccelerator_;
			const Error e = renderSceneKernel(request);
			if (e.ok() || e.code() == ErrorCode::Cancelled || e.code() == ErrorCode::Value) {
				return e;
			}
			log.warning("The scene falls back to the CPU backend: " + e.describe());
			request.accelerator = GpuApi::None;
		}
	}
	return renderSceneKernel(request);
}

OFXGRIP_NAMESPACE_END
