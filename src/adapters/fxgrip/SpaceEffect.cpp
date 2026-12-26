// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/SpaceEffect.hpp>

#include <ofxgrip/adapters/fxgrip/SceneExtension.hpp>
#include <ofxgrip/adapters/fxgrip/KernelEffect.hpp>

#include <cstdlib>
#include <string>
#include <string_view>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

// ---- SpaceEffect --------------------------------------------------------------------------------

Error SpaceEffect::buildParticles(const RenderContext&, const SceneSnapshot&, std::vector<ParticleSprite>&)
{
	return Error::none();
}

ParticleEmitter& SpaceEffect::emitter(std::size_t index)
{
	std::lock_guard lock(emittersMutex_);
	std::unique_ptr<ParticleEmitter>& slot = emitters_[index];
	if (!slot) {
		slot = std::make_unique<ParticleEmitter>();
	}
	return *slot;
}

double SpaceEffect::renderSeconds(const RenderContext& context) noexcept
{
	const RenderInfo& info = context.snapshot.info();
	return info.frameRate > 0 ? info.time / info.frameRate : info.time;
}

Error SpaceEffect::renderWithEngine(RenderContext& context, const SceneSnapshot& scene)
{
	if (context.outputIsGpu()) {
		return Error::make(ErrorCode::Unsupported, "A scene engine draws CPU frames only");
	}
	SceneRenderRequest request;
	request.scene = scene;
	if (Error e = buildParticles(context, scene, request.particles)) {
		return e;
	}
	request.drawsLayer = rendersSourceLayerPlane_;
	if (const InputImage* source = context.source(); source != nullptr && source->connected && !source->isGpu()) {
		request.source = source->view;
	}
	request.destination = context.output;
	request.time = renderSeconds(context);
	return sceneEngine_->render(request);
}

Error SpaceEffect::render(RenderContext& context)
{
	const SceneSnapshot scene = sceneFrom(context.snapshot).value_or(SceneSnapshot{});
	if (sceneEngine_) {
		return renderWithEngine(context, scene);
	}
	KernelSceneRequest request;
	request.scene = scene;
	if (Error e = buildParticles(context, scene, request.particles)) {
		return e;
	}
	request.drawsLayer = rendersSourceLayerPlane_;
	if (const InputImage* source = context.source(); source != nullptr && source->connected) {
		request.source.connected = true;
		if (source->isGpu()) {
			request.source.gpu = source->gpu;
		} else {
			request.source.cpu = source->view;
		}
	}
	request.destination.connected = true;
	if (context.outputIsGpu()) {
		request.destination.gpu = context.outputGpu;
	} else {
		request.destination.cpu = context.output;
	}
	request.window = context.args.renderWindow;
	request.threading = &services().threading();
	request.abort = [&context]() { return context.abortRequested(); };

	if (!context.outputIsGpu() && cpuAccelerator_ != GpuApi::None) {
		KernelBackend* backend = KernelEngine::shared().backend(cpuAccelerator_);
		if (hasSceneKernelBuild(cpuAccelerator_) && backend != nullptr && backend->available()) {
			request.accelerator = cpuAccelerator_;
			const Error e = renderSceneKernel(request);
			if (e.ok() || e.code() == ErrorCode::Cancelled || e.code() == ErrorCode::Value) {
				return e;
			}
			services().log().warning("The scene falls back to the CPU backend: " + e.describe());
			request.accelerator = GpuApi::None;
		}
	}
	return renderSceneKernel(request);
}

// ---- SpaceEffectFactory -------------------------------------------------------------------------

SpaceEffectFactory::SpaceEffectFactory(EffectManifest base, ParameterId firstSceneId, unsigned lightCount) : manifest_(std::move(base))
{
	registerKernelBackends();
	addSceneParameters(manifest_, firstSceneId, lightCount);
	manifest_.capabilities.cpuRender = true;
	manifest_.capabilities.metalRender = hasSceneKernelBuild(GpuApi::Metal);
	manifest_.capabilities.cudaRender = hasSceneKernelBuild(GpuApi::Cuda);
	manifest_.capabilities.openCLRender = false;
	manifest_.capabilities.openGLRender = false;
	if (Error e = manifest_.validate()) {
		error_ = e;
	}
}

void SpaceEffectFactory::onLoad(const HostProfile&, LogService& log)
{
	if (const char* named = std::getenv("OFXGRIP_KERNEL_ACCELERATOR"); named != nullptr) {
		const std::string_view choice(named);
		if (choice == "vulkan") {
			cpuAccelerator_ = GpuApi::Vulkan;
		} else if (choice == "none") {
			cpuAccelerator_ = GpuApi::None;
		} else if (!choice.empty()) {
			log.warning("OFXGRIP_KERNEL_ACCELERATOR names no accelerator: " + std::string(choice));
		}
	}
	// A GPU path stays declared only when this machine loads the scene kernel's build for it.
	const auto withdrawUnloadable = [&log](GpuApi api, bool& declared) {
		if (!declared) {
			return;
		}
		const std::string name(toString(api));
		const KernelBackend* backend = KernelEngine::shared().backend(api);
		const KernelImplementation* implementation = sceneKernelImplementation(api);
		if (backend == nullptr || !backend->available() || implementation == nullptr || !backend->accepts(*implementation)) {
			declared = false;
			log.info("The scene kernel does not run on " + name + " on this machine, so the effect declares no " + name + " render");
		}
	};
	withdrawUnloadable(GpuApi::Metal, manifest_.capabilities.metalRender);
	withdrawUnloadable(GpuApi::Cuda, manifest_.capabilities.cudaRender);
	manifest_.capabilities.cudaStream = manifest_.capabilities.cudaStream && manifest_.capabilities.cudaRender;
	if (error_) {
		log.error("The Space effect's manifest is invalid: " + error_.describe());
	}
}

std::unique_ptr<Effect> SpaceEffectFactory::finish(std::unique_ptr<SpaceEffect> effect)
{
	if (effect) {
		effect->setCpuAccelerator(cpuAccelerator_);
		if (sceneEngineMaker_) {
			effect->setSceneEngine(sceneEngineMaker_());
		}
	}
	return effect;
}

void SpaceEffectFactory::setSceneEngineMaker(SceneEngineMaker maker)
{
	sceneEngineMaker_ = std::move(maker);
	const bool kernelOnly = !sceneEngineMaker_;
	manifest_.capabilities.metalRender = kernelOnly && hasSceneKernelBuild(GpuApi::Metal);
	manifest_.capabilities.cudaRender = kernelOnly && hasSceneKernelBuild(GpuApi::Cuda);
}

OFXGRIP_FXGRIP_NAMESPACE_END
