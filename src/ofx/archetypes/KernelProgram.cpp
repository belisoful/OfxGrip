// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/archetypes/KernelProgram.hpp>

#include <ofxgrip/ofx/components/FontMenu.hpp>
#include <ofxgrip/core/Curve.hpp>
#include <ofxgrip/core/Gradient.hpp>
#include <ofxgrip/core/KernelGeometry.hpp>
#include <ofxgrip/ofx/api/Names.hpp>
#include <ofxgrip/ofx/effect/FrameworkParams.hpp>
#include <ofxgrip/ofx/features/Visibility.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>
#include <span>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

const KernelProgram::Build* KernelProgram::build(GpuApi api) const noexcept
{
	const auto it = builds.find(api);
	return it == builds.end() ? nullptr : &it->second;
}

KernelPrograms::KernelPrograms(const std::vector<KernelRecord>& kernels)
{
	for (const KernelRecord& record : kernels) {
		if (Error e = add(record)) {
			error_ = e;
			return;
		}
	}
}

Error KernelPrograms::add(const KernelRecord& record, std::string_view hostFamily, std::string_view os)
{
	KernelProgram program;
	program.record = record;
	if (Error e = KernelMetadata::scan(record.slangSource, program.metadata)) {
		return e.with("kernel", record.name);
	}
	catalog_.add(record);
	for (const GpuApi api : {GpuApi::None, GpuApi::Metal, GpuApi::Cuda, GpuApi::OpenCL, GpuApi::Vulkan}) {
		const KernelImplementation* implementation = catalog_.resolve(record.name, api, hostFamily, os);
		if (implementation == nullptr) {
			continue;
		}
		KernelProgram::Build build;
		build.implementation = implementation;
		if (implementation->universal || !implementation->layoutJson.empty()) {
			build.error = KernelLayout::parse(implementation->layoutJson, build.layout);
			if (build.error.ok()) {
				build.error = KernelBindingPlan::resolve(build.layout, program.metadata, build.plan);
			}
		}
		program.builds[api] = std::move(build);
	}
	const auto existing = std::find_if(programs_.begin(), programs_.end(), [&](const KernelProgram& each) { return each.record.name == record.name; });
	if (existing != programs_.end()) {
		*existing = std::move(program);
	} else {
		programs_.push_back(std::move(program));
	}
	return Error::none();
}

const KernelProgram* KernelPrograms::find(std::string_view name) const noexcept
{
	const auto it = std::find_if(programs_.begin(), programs_.end(), [&](const KernelProgram& each) { return each.record.name == name; });
	return it == programs_.end() ? nullptr : &*it;
}

bool KernelPrograms::loadOn(GpuApi api, LogService* log) const
{
	const std::string name(toString(api));
	const KernelBackend* backend = KernelEngine::shared().backend(api);
	if (backend == nullptr || !backend->available()) {
		if (log != nullptr) {
			log->info("No " + name + " backend runs on this machine, so the effect declares no " + name + " render");
		}
		return false;
	}
	for (const KernelProgram& program : programs_) {
		const KernelProgram::Build* build = program.build(api);
		if (build != nullptr && build->implementation != nullptr && !backend->accepts(*build->implementation)) {
			if (log != nullptr) {
				log->warning("Kernel " + program.record.name + ": this machine does not load its " + name + " build, so the effect declares no " + name + " render");
			}
			return false;
		}
	}
	return true;
}

void KernelPrograms::logFailures(LogService& log) const
{
	for (const KernelProgram& program : programs_) {
		for (const auto& [api, build] : program.builds) {
			if (build.error) {
				log.error("Kernel " + program.record.name + " on " + std::string(toString(api)) + ": " + build.error.describe());
			}
		}
		for (const std::string& word : program.metadata.unreadWords) {
			log.warning("Kernel " + program.record.name + ": OfxGrip does not read " + word);
		}
	}
}

bool kernelsConvertColorOn(GpuApi api, LogService* log)
{
	const bool converts = KernelEngine::shared().convertsColorOn(api);
	if (!converts && log != nullptr) {
		const std::string name(toString(api));
		log->warning("No colourspace conversion runs on " + name + " on this machine, so the effect declares no " + name + " render");
	}
	return converts;
}

GpuApi openCpuAccelerator(GpuApi setting, LogService* log)
{
	if (const char* named = std::getenv("OFXGRIP_KERNEL_ACCELERATOR"); named != nullptr) {
		const std::string_view choice(named);
		if (choice == "vulkan") {
			setting = GpuApi::Vulkan;
		} else if (choice == "none") {
			setting = GpuApi::None;
		} else if (!choice.empty() && log != nullptr) {
			log->warning("OFXGRIP_KERNEL_ACCELERATOR names no accelerator: " + std::string(choice));
		}
	}
	if (setting != GpuApi::None) {
		// Asking opens the accelerator's device here, and never inside the first render.
		const KernelBackend* backend = KernelEngine::shared().backend(setting);
		const bool ready = backend != nullptr && backend->available();
		if (log != nullptr) {
			log->info("Kernels render CPU frames on " + std::string(toString(setting)) + (ready ? "" : ": unavailable, the CPU backend renders them"));
		}
	}
	return setting;
}

// ---- parameters ----------------------------------------------------------------------------------

namespace {

std::optional<ParamType> paramTypeOf(ParameterType type) noexcept
{
	switch (type) {
	case ParameterType::Float:
	case ParameterType::Angle:
	case ParameterType::Percent: return ParamType::Double;
	case ParameterType::Int:
	case ParameterType::Random: return ParamType::Integer;
	case ParameterType::Toggle:
	case ParameterType::Switch: return ParamType::Boolean;
	case ParameterType::Point: return ParamType::Double2D;
	case ParameterType::Point3D: return ParamType::Double3D;
	case ParameterType::RGB: return ParamType::RGB;
	case ParameterType::RGBA: return ParamType::RGBA;
	case ParameterType::Menu: return ParamType::Choice;
	case ParameterType::String: return ParamType::String;
	case ParameterType::Gradient:
	case ParameterType::Curves:
	case ParameterType::PathID:
	case ParameterType::Custom: return ParamType::Custom;
	case ParameterType::PushButton: return ParamType::PushButton;
	case ParameterType::Group:
	case ParameterType::Section: return ParamType::Group;
	default: return std::nullopt;
	}
}

/*! A default in the kind of value the type holds. Nothing where the record's is of another kind, and
    the parameter then starts at zero, black, or no text. */
Value defaultOf(const Value& value, ParamType type)
{
	switch (type) {
	case ParamType::Double: return Value(value.toDouble(0.0));
	case ParamType::Integer:
	case ParamType::Choice: return Value(value.toInt(0));
	case ParamType::Boolean: return Value(value.toBool(false));
	case ParamType::Double2D: return value.is<Point2D>() ? value : Value();
	case ParamType::Double3D: return value.is<Point3D>() ? value : Value();
	case ParamType::RGB:
		if (const RGBA* color = value.tryAs<RGBA>()) {
			return Value(RGB{color->r, color->g, color->b});
		}
		return value.is<RGB>() ? value : Value();
	case ParamType::RGBA:
		if (const RGB* color = value.tryAs<RGB>()) {
			return Value(RGBA{color->r, color->g, color->b, 1.0});
		}
		return value.is<RGBA>() ? value : Value();
	default: return value.is<std::string>() ? value : Value();
	}
}

/*! A limit with one number holds for every dimension. */
std::vector<double> limitOf(const std::vector<double>& numbers, ParamType type)
{
	const std::size_t dimensions = static_cast<std::size_t>(paramDimensions(type));
	return numbers.size() == 1 ? std::vector<double>(dimensions, numbers.front()) : numbers.size() == dimensions ? numbers : std::vector<double>{};
}

void declareRecords(ContextDescriptor& context, const std::vector<KernelParameter>& records, const std::string& parent)
{
	for (const KernelParameter& record : records) {
		if (record.type == ParameterType::ImageRef) {
			context.addClip(record.key).label(record.label).optional();
			continue;
		}
		const auto has = [&](std::string_view flag) { return std::find(record.flags.begin(), record.flags.end(), flag) != record.flags.end(); };
		if (record.type == ParameterType::FontMenu) {
			context.add<FontMenu>(FontMenuOptions{.parameter = record.key, .label = record.label, .family = record.defaultValue.is<std::string>() ? record.defaultValue.as<std::string>() : std::string(), .parent = {ParamHandle{parent}}, .id = record.id});
			std::deque<ParamDeclaration>& declarations = FrameworkParams::declarations(context.params());
			const auto menu = std::find_if(declarations.begin(), declarations.end(), [&](const ParamDeclaration& each) { return each.name == record.key; });
			menu->hint = record.hint;
			menu->secret = has("hidden");
			menu->enabled = !has("disabled");
			continue;
		}
		const std::optional<ParamType> type = paramTypeOf(record.type);
		if (!type) {
			context.params().fail(Error::make(ErrorCode::InvalidParameter, "A kernel's parameter has a type a native effect lacks").with("parameter", record.key).with("type", std::string(toString(record.type))));
			return;
		}
		ParamDeclaration& declaration = FrameworkParams::declare(context.params(), record.key, *type, record.id);
		declaration.label = record.label;
		declaration.hint = record.hint;
		declaration.parent = parent;
		declaration.secret = has("hidden");
		declaration.enabled = !has("disabled");
		declaration.open = !has("collapsed");
		if (has("notanimatable")) {
			declaration.animates = false;
		}
		if (*type == ParamType::Group) {
			declareRecords(context, record.children, record.key);
			continue;
		}
		declaration.defaultValue = defaultOf(record.defaultValue, *type);
		if (record.fractionalDefault) {
			declaration.defaultCoordinates = CoordinateSystem::Normalised;
		}
		declaration.minimum = limitOf(record.minimum, *type);
		declaration.maximum = limitOf(record.maximum, *type);
		declaration.displayMinimum = limitOf(record.displayMinimum, *type);
		declaration.displayMaximum = limitOf(record.displayMaximum, *type);
		declaration.increment = record.increment;
		declaration.digits = record.digits;
		declaration.doubleType = record.type == ParameterType::Angle ? DoubleType::Angle : *type == ParamType::Double2D ? DoubleType::XYAbsolute : DoubleType::Plain;
		for (const ChoiceOption& option : record.options) {
			declaration.options.push_back({option.label.empty() ? option.key : option.label, {}, std::nullopt});
		}
	}
}

/*! The image a kernel samples for a gradient or a curve set. A text it cannot read gives a clear
    gradient, or neutral curves. */
KernelImage lookupImage(const KernelProgram& program, const KernelBinding& binding, const KernelValueMap& values)
{
	const auto found = values.find(binding.id);
	const KernelParameter* record = program.metadata.parameter(binding.id);
	const std::string text = found != values.end() && found->second.is<std::string>() ? found->second.as<std::string>() : std::string();
	std::shared_ptr<ImageBuffer> pixels;
	if (binding.type == ParameterType::Gradient) {
		GradientData gradient;
		static_cast<void>(GradientData::fromText(text, gradient));
		pixels = std::make_shared<ImageBuffer>(gradientImage(gradient, record != nullptr ? record->gradientSamples : kGradientTextureWidth));
	} else {
		CurveSet curves;
		static_cast<void>(CurveSet::fromText(text, curves));
		pixels = std::make_shared<ImageBuffer>(curveSetImage(curves, record != nullptr ? std::span<const CurveChannel>(record->curves) : std::span<const CurveChannel>()));
	}
	KernelImage image;
	image.connected = true;
	image.cpu = pixels->view();
	image.owner = pixels;
	image.colorManaged = false;
	return image;
}

/*! Where the destination shows a placed image, from destination pixels to the image's. */
Transform2D placedPixels(const RenderFrame& frame, const Transform2D& placement, const ImageDesc& image, Point2D imageScale, const ImageDesc& destination)
{
	const Point2D scale = frame.args.renderScale;
	const std::optional<Transform2D> back = placement.inverse();
	if (!back) {
		// Every pixel reads one point outside the image.
		const RectI& b = image.bounds;
		return Transform2D{{0, 0, static_cast<double>(b.x1 - b.width()), 0, 0, static_cast<double>(b.y1 - b.height()), 0, 0, 1}};
	}
	const Transform2D canonical = Transform2D::scaling({destination.pixelAspect / scale.x, 1.0 / scale.y});
	return Transform2D::scaling({imageScale.x / image.pixelAspect, imageScale.y}) * *back * canonical;
}

/*! The canonical region of an image. */
RectD imageRegion(const ImageDesc& image, Point2D scale)
{
	const RectI& r = image.regionOfDefinition.empty() ? image.bounds : image.regionOfDefinition;
	const double x = image.pixelAspect / scale.x;
	const double y = 1.0 / scale.y;
	return {r.x1 * x, r.y1 * y, r.x2 * x, r.y2 * y};
}

Error runBuild(RenderFrame& frame, const KernelRun& run, const KernelProgram::Build& build, GpuApi accelerator)
{
	const KernelMetadata& metadata = run.program.metadata;
	const double pixelScale = frame.args.renderScale.x > 0.0 ? frame.args.renderScale.x : 1.0;
	KernelDispatch dispatch;
	dispatch.layout = &build.layout;
	dispatch.implementation = build.implementation;
	dispatch.plan = &build.plan;
	dispatch.cacheKey = run.cacheKey;
	dispatch.constants = packKernelConstants(build.plan, run.values, pixelScale);
	dispatch.window = frame.args.renderWindow;
	dispatch.pixelScale = frame.args.renderScale;
	dispatch.destination.connected = true;
	dispatch.accelerator = accelerator;
	if (frame.outputIsGpu()) {
		dispatch.destination.gpu = frame.outputGpu;
	} else {
		dispatch.destination.cpu = frame.output;
	}
	const ImageDesc& destination = dispatch.destination.desc();
	dispatch.uniforms = packKernelUniforms(build.layout, build.plan, run.values, pixelScale, {frame.args.renderScale.x / destination.pixelAspect, frame.args.renderScale.y});
	const auto imageOf = [](const InputImage& input) {
		KernelImage image;
		image.connected = input.connected;
		if (input.isGpu()) {
			image.gpu = input.gpu;
		} else {
			image.cpu = input.view;
		}
		return image;
	};
	const auto place = [&](ParameterId id, const KernelImage& image, Point2D scale) {
		if (const KernelPlacement* placement = metadata.placementOf(id); placement != nullptr && image.connected) {
			const ImageDesc& desc = image.desc();
			dispatch.placements[id] = placedPixels(frame, kernelPlacementTransform(*placement, run.values, imageRegion(desc, scale)), desc, scale, destination);
		}
	};
	for (const InputImage& input : frame.inputs) {
		const KernelBinding* binding = metadata.bindingForKey(input.clip);
		if (binding != nullptr && binding->type == ParameterType::ImageRef) {
			const KernelImage& image = dispatch.keyedImages[binding->id] = imageOf(input);
			place(binding->id, image, frame.args.renderScale);
		} else if (run.sources.empty()) {
			dispatch.sources.push_back(imageOf(input));
		}
	}
	for (const std::string& clip : run.sources) {
		const InputImage* input = frame.input(clip);
		dispatch.sources.push_back(input != nullptr ? imageOf(*input) : KernelImage{});
	}
	if (!metadata.frames.empty()) {
		const InputImage* source = frame.input(kClipSource);
		const Time time = source != nullptr ? source->time : frame.args.time;
		for (const KernelFrame& declared : metadata.frames) {
			const InputImage* image = frame.inputAt(kClipSource, time + kernelFrameOffset(declared, run.values));
			dispatch.frames.push_back(image != nullptr ? imageOf(*image) : KernelImage{});
		}
	}
	for (const KernelBinding& binding : metadata.bindings) {
		if (binding.type == ParameterType::Gradient || binding.type == ParameterType::Curves) {
			dispatch.keyedImages[binding.id] = lookupImage(run.program, binding, run.values);
		}
	}
	for (const auto& [id, pixels] : run.images) {
		KernelImage& image = dispatch.keyedImages[id];
		image.connected = true;
		image.cpu = pixels->view();
		image.owner = pixels;
		image.colorManaged = false;
		place(id, image, pixels->desc().renderScale);
	}
	dispatch.threading = &frame.threading();
	dispatch.abort = [&frame]() { return frame.abortRequested(); };
	if (const std::optional<ColorSpace> host = frame.snapshot.colorSpace()) {
		const ColorSpace working = metadata.colorSpace.resolve(*host);
		dispatch.color.toKernel = colorConversion(*host, working);
		dispatch.color.toHost = colorConversion(working, *host);
	}
	if (run.prepare) {
		run.prepare(dispatch);
	}
	return KernelEngine::shared().run(dispatch);
}

void collectRules(const std::vector<KernelParameter>& records, std::vector<VisibilityRule>& out)
{
	for (const KernelParameter& record : records) {
		if (!record.visibleWhen.empty() || !record.enabledWhen.empty()) {
			out.push_back({record.key, record.visibleWhen, record.enabledWhen});
		}
		collectRules(record.children, out);
	}
}

}  // namespace

std::shared_ptr<ImageBuffer> kernelPicture(const ImageBuffer& image)
{
	ImageDesc desc = image.desc();
	desc.components = Components::RGBA;
	desc.depth = BitDepth::Float;
	auto pixels = std::make_shared<ImageBuffer>(desc);
	const ImageView from = image.view();
	const ImageView to = pixels->view();
	const std::size_t components = componentCount(image.desc().components);
	const bool alphaOnly = image.desc().components == Components::Alpha;
	for (int y = desc.bounds.y1; y < desc.bounds.y2; ++y) {
		for (int x = desc.bounds.x1; x < desc.bounds.x2; ++x) {
			const std::uint8_t* pixel = from.pixel(x, y);
			for (std::size_t c = 0; c < 4; ++c) {
				const float value = alphaOnly ? (c == 3 ? readComponent(pixel, image.desc().depth, 0) : 0.0f) : c < components ? readComponent(pixel, image.desc().depth, c) : 1.0f;
				writeComponent(to.pixel(x, y), BitDepth::Float, c, value);
			}
		}
	}
	return pixels;
}

bool setKernelImage(KernelImageMap& images, const KernelMetadata& metadata, std::string_view key, const ImageBuffer& image)
{
	const KernelBinding* binding = metadata.bindingForKey(key);
	if (binding == nullptr || !binding->computed || binding->type != ParameterType::ImageRef) {
		return false;
	}
	images[binding->id] = kernelPicture(image);
	return true;
}

void declareKernels(ContextDescriptor& context, const KernelPrograms& kernels)
{
	std::vector<VisibilityRule> rules;
	for (const KernelProgram& program : kernels.programs()) {
		declareRecords(context, program.metadata.parameters, {});
		collectRules(program.metadata.parameters, rules);
		if (!program.metadata.frames.empty()) {
			context.clip(kClipSource).temporalAccess();
		}
	}
	if (!rules.empty()) {
		context.add<Visibility>(rules);
	}
}

std::optional<ClipFrames> kernelFramesNeeded(const KernelPrograms& kernels, Time time, const RenderInfo& info, const KernelValuesOf& valuesOf)
{
	const Time current = info.sourceTime.value_or(time);
	std::vector<FrameRange> ranges;
	for (const KernelProgram& program : kernels.programs()) {
		if (program.metadata.frames.empty()) {
			continue;
		}
		const KernelValueMap values = valuesOf(program);
		for (const KernelFrame& frame : program.metadata.frames) {
			if (ranges.empty()) {
				// A retimer's source time can lie between two frames.
				ranges.push_back(info.sourceTime ? FrameRange{std::floor(current), std::ceil(current)} : FrameRange{time, time});
			}
			const Time at = ranges.front().first + kernelFrameOffset(frame, values);
			if (std::find(ranges.begin(), ranges.end(), FrameRange{at, at}) == ranges.end()) {
				ranges.push_back({at, at});
			}
		}
	}
	return ranges.empty() ? std::nullopt : std::optional<ClipFrames>(ClipFrames{{kClipSource, std::move(ranges)}});
}

std::vector<std::string> kernelSourceClips(const KernelPrograms& kernels, const std::deque<ClipDeclaration>& clips)
{
	std::vector<std::string> sources;
	for (const ClipDeclaration& clip : clips) {
		bool keyed = clip.mask;
		for (const KernelProgram& program : kernels.programs()) {
			const KernelBinding* binding = program.metadata.bindingForKey(clip.name);
			keyed = keyed || (binding != nullptr && binding->type == ParameterType::ImageRef);
		}
		if (!keyed) {
			sources.push_back(clip.name);
		}
	}
	return sources;
}

RectD projectRegion(HostInstance& host)
{
	const Point2D size = host.time().projectSize();
	const Point2D offset = host.time().projectOffset();
	return {offset.x, offset.y, offset.x + size.x, offset.y + size.y};
}

std::optional<RectD> kernelRegionOfDefinition(const KernelPrograms& kernels, const std::vector<std::string>& sources, const ClipRegion& regionOf, const RectD& project, const KernelValuesOf& valuesOf, const KernelImagesOf& imagesOf)
{
	bool declared = false;
	RectD region;
	for (const KernelProgram& program : kernels.programs()) {
		const KernelMetadata& metadata = program.metadata;
		if (metadata.placements.empty() && metadata.drawAreas.empty()) {
			continue;
		}
		declared = true;
		const KernelValueMap values = valuesOf(program);
		const KernelImageMap images = imagesOf ? imagesOf(program) : KernelImageMap{};
		region = region.unite(kernelDrawBounds(metadata, values));
		for (const KernelPlacement& placement : metadata.placements) {
			const KernelBinding& binding = *metadata.bindingForId(placement.image);
			std::optional<RectD> image;
			if (!binding.computed) {
				image = regionOf(binding.key);
			} else if (const auto made = images.find(binding.id); made != images.end()) {
				image = imageRegion(made->second->desc(), made->second->desc().renderScale);
			}
			if (image) {
				region = region.unite(kernelPlacementTransform(placement, values, *image).bounds(*image).value_or(RectD{}));
			}
		}
	}
	if (!declared) {
		return std::nullopt;
	}
	if (sources.empty()) {
		region = region.unite(project);
	}
	for (const std::string& clip : sources) {
		region = region.unite(regionOf(clip).value_or(RectD{}));
	}
	return region.empty() ? std::nullopt : std::optional<RectD>(region);
}

std::optional<ClipRegions> kernelRegionsOfInterest(const KernelPrograms& kernels, const ClipRegion& regionOf, const RegionArgs& args, const KernelValuesOf& valuesOf)
{
	ClipRegions regions;
	const double x = 1.0 / args.renderScale.x;
	const double y = 1.0 / args.renderScale.y;
	for (const KernelProgram& program : kernels.programs()) {
		if (program.metadata.placements.empty()) {
			continue;
		}
		const KernelValueMap values = valuesOf(program);
		for (const KernelPlacement& placement : program.metadata.placements) {
			if (program.metadata.bindingForId(placement.image)->computed) {
				continue;
			}
			const std::string& clip = program.metadata.bindingForId(placement.image)->key;
			const std::optional<RectD> image = regionOf(clip);
			const std::optional<Transform2D> back = image ? kernelPlacementTransform(placement, values, *image).inverse() : std::nullopt;
			const std::optional<RectD> shown = back ? back->bounds(args.regionOfInterest) : std::nullopt;
			if (!shown) {
				continue;
			}
			const RectD needed = RectD{shown->x1 - x, shown->y1 - y, shown->x2 + x, shown->y2 + y}.intersect(*image);
			if (!needed.empty()) {
				RectD& region = regions[clip];
				region = region.unite(needed);
			}
		}
	}
	return regions.empty() ? std::nullopt : std::optional<ClipRegions>(std::move(regions));
}

Error runKernel(RenderFrame& frame, const KernelRun& run)
{
	const std::string& name = run.program.record.name;
	const GpuApi api = frame.outputIsGpu() ? frame.outputGpu.api : GpuApi::None;
	if (api == GpuApi::None && run.cpuAccelerator != GpuApi::None) {
		const KernelProgram::Build* accelerated = run.program.build(run.cpuAccelerator);
		const KernelBackend* backend = KernelEngine::shared().backend(run.cpuAccelerator);
		if (accelerated != nullptr && !accelerated->error && backend != nullptr && backend->available()) {
			const Error e = runBuild(frame, run, *accelerated, run.cpuAccelerator);
			if (e.ok() || e.code() == ErrorCode::Cancelled) {
				return e;
			}
			run.log.warning("Kernel " + name + " falls back to the CPU backend: " + e.describe());
		}
	}
	const KernelProgram::Build* build = run.program.build(api);
	if (build == nullptr) {
		return Error::make(ErrorCode::Unsupported, "The kernel has no build for this API").with("kernel", name).with("api", std::string(toString(api)));
	}
	if (build->error) {
		return build->error;
	}
	return runBuild(frame, run, *build, GpuApi::None);
}

OFXGRIP_NAMESPACE_END
