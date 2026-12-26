// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/KernelEffect.hpp>

#include <ofxgrip/adapters/fxgrip/KernelManifest.hpp>

#include <ofxgrip/ofx/api/Names.hpp>

#include <algorithm>
#include <optional>
#include <set>
#include <utility>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

Error KernelSet::add(const KernelRecord& record, std::string_view hostFamily, std::string_view os)
{
	if (Error e = programs_.add(record, hostFamily, os)) {
		return e;
	}
	CompiledKernel compiled{*programs_.find(record.name), {}};
	if (Error e = kernelParameterSpecs(compiled.metadata.parameters, compiled.parameters)) {
		return e.with("kernel", record.name);
	}
	for (CompiledKernel& existing : kernels_) {
		if (existing.record.name == record.name) {
			existing = std::move(compiled);
			return Error::none();
		}
	}
	kernels_.push_back(std::move(compiled));
	return Error::none();
}

const CompiledKernel* KernelSet::find(std::string_view name) const noexcept
{
	for (const CompiledKernel& kernel : kernels_) {
		if (kernel.record.name == name) {
			return &kernel;
		}
	}
	return nullptr;
}

Error KernelSet::collectParameters(std::vector<ParameterSpec>& out) const
{
	std::set<ParameterId> ids;
	std::set<std::string> keys;
	for (const CompiledKernel& kernel : kernels_) {
		for (const ParameterSpec& spec : kernel.parameters) {
			std::vector<ParameterSpec> flat{spec};
			for (const ParameterSpec& child : spec.children) {
				flat.push_back(child);
			}
			for (const ParameterSpec& each : flat) {
				if (!ids.insert(each.id).second) {
					return Error::make(ErrorCode::InvalidManifest, "Two kernels declare the same parameter identifier").with("parameter", std::to_string(each.id)).with("kernel", kernel.record.name);
				}
				if (!keys.insert(each.key).second) {
					return Error::make(ErrorCode::InvalidManifest, "Two kernels declare the same parameter key").with("key", each.key).with("kernel", kernel.record.name);
				}
			}
			out.push_back(spec);
		}
	}
	return Error::none();
}

std::vector<ClipSpec> KernelSet::imageClips() const
{
	std::vector<ClipSpec> clips;
	for (const CompiledKernel& kernel : kernels_) {
		for (const KernelBinding& binding : kernel.metadata.bindings) {
			// The effect draws a computed image, so no input stands for it.
			if (binding.type != ParameterType::ImageRef || binding.computed) {
				continue;
			}
			bool present = false;
			for (const ClipSpec& clip : clips) {
				present = present || clip.name == binding.key;
			}
			if (present) {
				continue;
			}
			ClipSpec clip;
			clip.name = binding.key;
			const ParameterSpec* spec = nullptr;
			for (const ParameterSpec& candidate : kernel.parameters) {
				if (candidate.id == binding.id) {
					spec = &candidate;
				}
			}
			clip.label = spec != nullptr && !spec->label.empty() ? spec->label : binding.key;
			clip.optional = true;
			clips.push_back(std::move(clip));
		}
	}
	return clips;
}

// ---- KernelEffect -------------------------------------------------------------------------------

void KernelEffect::onPrepareDispatch(KernelDispatch&, const CompiledKernel&) {}

void KernelEffect::onKernelValues(const KernelProgram&, const RenderSnapshot&, KernelValueMap&) {}

void KernelEffect::onKernelImages(const KernelProgram&, const RenderSnapshot&, KernelImageMap&) {}

KernelValueMap KernelEffect::kernelValues(const KernelProgram& kernel, const RenderSnapshot& snapshot)
{
	KernelValueMap values = snapshot.values();
	onKernelValues(kernel, snapshot, values);
	return values;
}

Error KernelEffect::render(RenderContext& context)
{
	if (kernels_ == nullptr || kernels_->primary() == nullptr) {
		return Error::make(ErrorCode::InvalidManifest, "The effect has no kernel");
	}
	return dispatchKernel(context, kernels_->primary()->record.name);
}

Error KernelEffect::onFramesNeeded(Time time, const RenderSnapshot& snapshot, std::map<std::string, std::vector<FrameRange>>& frames, bool& handled)
{
	if (kernels_ == nullptr) {
		return Error::none();
	}
	if (std::optional<ClipFrames> needed = kernelFramesNeeded(kernels_->programs(), time, snapshot.info(), [&](const KernelProgram& kernel) { return kernelValues(kernel, snapshot); })) {
		frames = std::move(*needed);
		handled = true;
	}
	return Error::none();
}

Error KernelEffect::onRegionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot, RectD& regionOfDefinition, bool& handled)
{
	if (kernels_ == nullptr) {
		return Error::none();
	}
	const KernelPrograms& programs = kernels_->programs();
	if (const std::optional<RectD> region = kernelRegionOfDefinition(programs, kernelSourceClips(programs, clips()), [&](const std::string& name) { return clip(name).regionOfDefinition(args.time); }, projectRegion(host()), [&](const KernelProgram& kernel) { return kernelValues(kernel, snapshot); }, [&](const KernelProgram& kernel) {
		    KernelImageMap images;
		    onKernelImages(kernel, snapshot, images);
		    return images;
	    })) {
		regionOfDefinition = *region;
		handled = true;
	}
	return Error::none();
}

Error KernelEffect::onRegionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot, std::map<std::string, RectD>& regions, bool& handled)
{
	if (kernels_ == nullptr) {
		return Error::none();
	}
	if (std::optional<ClipRegions> needed = kernelRegionsOfInterest(kernels_->programs(), [&](const std::string& name) { return clip(name).regionOfDefinition(args.time); }, args, [&](const KernelProgram& kernel) { return kernelValues(kernel, snapshot); })) {
		regions = std::move(*needed);
		handled = true;
	}
	return Error::none();
}

Error KernelEffect::dispatchKernel(RenderContext& context, std::string_view name, const KernelValueMap* values)
{
	if (kernels_ == nullptr) {
		return Error::make(ErrorCode::InvalidManifest, "The effect has no kernel set");
	}
	const CompiledKernel* kernel = kernels_->find(name);
	if (kernel == nullptr) {
		return Error::make(ErrorCode::NotFound, "The effect has no such kernel").with("kernel", std::string(name));
	}
	const KernelValueMap computed = values == nullptr ? kernelValues(*kernel, context.snapshot) : KernelValueMap{};
	KernelImageMap images;
	onKernelImages(*kernel, context.snapshot, images);
	return runKernel(context, {.program = *kernel,
	                           .values = values != nullptr ? *values : computed,
	                           .cacheKey = services().identity().pluginId + "." + kernel->record.name,
	                           .log = services().log(),
	                           .cpuAccelerator = cpuAccelerator_,
	                           .images = std::move(images),
	                           .prepare = [this, kernel](KernelDispatch& dispatch) { onPrepareDispatch(dispatch, *kernel); }});
}

// ---- KernelEffectFactory ------------------------------------------------------------------------

KernelEffectFactory::KernelEffectFactory(EffectManifest base, std::vector<KernelRecord> kernels) : manifest_(std::move(base))
{
	registerKernelBackends();
	for (const KernelRecord& record : kernels) {
		if (Error e = kernels_.add(record)) {
			error_ = e;
			return;
		}
	}
	std::vector<ParameterSpec> parameters;
	if (Error e = kernels_.collectParameters(parameters)) {
		error_ = e;
		return;
	}
	for (ParameterSpec& spec : parameters) {
		manifest_.parameters.push_back(std::move(spec));
	}
	std::vector<ClipSpec> clips = manifest_.effectiveClips();
	for (ClipSpec& clip : kernels_.imageClips()) {
		bool present = false;
		for (const ClipSpec& existing : clips) {
			present = present || existing.name == clip.name;
		}
		if (!present) {
			clips.push_back(std::move(clip));
		}
	}
	manifest_.clips = std::move(clips);
	if (Error e = declareFrames()) {
		error_ = e;
		return;
	}
	// The host sees only the paths on which every kernel resolves.
	Capabilities allowed = manifest_.capabilities;
	allowed.metalRender = true;
	allowed.cudaRender = true;
	allowed.openCLRender = true;
	allowed.cpuRender = true;
	manifest_.capabilities = kernelCapabilities(allowed, kernels_.catalog().resolvedApis("", currentOsName()));
	manifest_.capabilities.openGLRender = false;
	if (Error e = manifest_.validate()) {
		error_ = e;
	}
}

Error KernelEffectFactory::declareFrames()
{
	const std::vector<CompiledKernel>& kernels = kernels_.kernels();
	if (std::all_of(kernels.begin(), kernels.end(), [](const CompiledKernel& kernel) { return kernel.metadata.frames.empty(); })) {
		return Error::none();
	}
	const auto isSource = [](const ClipSpec& clip) { return clip.name == kClipSource; };
	std::vector<EffectKind> contexts = manifest_.identity.extraContexts;
	contexts.push_back(manifest_.identity.kind);
	for (const EffectKind context : contexts) {
		const std::vector<ClipSpec> clips = manifest_.clipsFor(context);
		if (std::none_of(clips.begin(), clips.end(), isSource)) {
			return Error::make(ErrorCode::InvalidManifest, "A kernel declares frames, and a context of the effect has no source clip").with("context", std::string(toString(context)));
		}
	}
	const auto source = std::find_if(manifest_.clips.begin(), manifest_.clips.end(), isSource);
	if (source != manifest_.clips.end()) {
		source->temporalAccess = true;
	}
	manifest_.capabilities.temporalClipAccess = true;
	return Error::none();
}

void KernelEffectFactory::onLoad(const HostProfile&, LogService& log)
{
	cpuAccelerator_ = openCpuAccelerator(cpuAccelerator_, &log);
	Capabilities& declared = manifest_.capabilities;
	const KernelPrograms& programs = kernels_.programs();
	declared.metalRender = declared.metalRender && programs.loadOn(GpuApi::Metal, &log);
	declared.openCLRender = declared.openCLRender && programs.loadOn(GpuApi::OpenCL, &log);
	declared.cudaRender = declared.cudaRender && programs.loadOn(GpuApi::Cuda, &log);
	// A colour-managed effect converts around its kernels, so a GPU path also needs the
	// conversion kernel's build.
	if (declared.colorManagement) {
		declared.metalRender = declared.metalRender && kernelsConvertColorOn(GpuApi::Metal, &log);
		declared.openCLRender = declared.openCLRender && kernelsConvertColorOn(GpuApi::OpenCL, &log);
		declared.cudaRender = declared.cudaRender && kernelsConvertColorOn(GpuApi::Cuda, &log);
	}
	declared.cudaStream = declared.cudaStream && declared.cudaRender;
	if (error_) {
		log.error("The kernel effect's manifest is invalid: " + error_.describe());
	}
	programs.logFailures(log);
}

std::unique_ptr<Effect> KernelEffectFactory::finish(std::unique_ptr<KernelEffect> effect)
{
	if (effect) {
		effect->setKernels(&kernels_);
		effect->setCpuAccelerator(cpuAccelerator_);
	}
	return effect;
}

OFXGRIP_FXGRIP_NAMESPACE_END
