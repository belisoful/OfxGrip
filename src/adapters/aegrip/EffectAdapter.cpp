// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "EffectAdapter.hpp"

#include "Overlays.hpp"

#include <ofxgrip/adapters/aegrip/FrameKernel.hpp>
#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/ofx/api/Names.hpp>
#include <ofxgrip/ofx/archetypes/KernelProgram.hpp>
#include <ofxgrip/ofx/components/Unpremultiply.hpp>

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

constexpr std::string_view kInstanceKey = "aegrip.instance";
constexpr std::string_view kKnownParamsKey = "aegrip.params";

/*! Saves the instance's data whenever the framework saves the state. */
class InstanceKeeper final : public Component {
public:
	explicit InstanceKeeper(EffectAdapter& owner) : owner_(owner) {}
	Error flush(ImageEffect&) override { return owner_.saveInstance(); }
	Error syncPrivateData(ImageEffect&) override { return owner_.saveInstance(); }

private:
	EffectAdapter& owner_;
};

[[noreturn]] void fail(Error error)
{
	throw OfxGripException(std::move(error));
}

/*! A time in the host's frames. An exact time goes through a division, so a whole frame is restored. */
Time hostFrames(HostTime time, Rational rate) noexcept
{
	const Time frames = time.frames(rate);
	const Time whole = std::round(frames);
	return std::abs(frames - whole) < 1e-6 ? whole : frames;
}

}  // namespace

/*! The applied effect as the edit hooks and the controls reach it. */
class EffectAdapter::Live final : public ParamHost, public ControlHost {
public:
	explicit Live(EffectAdapter& owner) : owner_(owner), profile_(owner.host().profile()) {}

	const HostProfile& profile() const noexcept override { return profile_; }
	LayerGrid grid() const override { return owner_.gridAt(now(), {1, 1}); }
	Error readCurrent(const ParamSpec& spec, ParamValue& out) override { return read(spec, changeTime_, out); }
	Error readAt(const ParamSpec& spec, HostTime time, ParamValue& out) override { return read(spec, hostFrames(time, frameRate()), out); }
	Error write(const ParamSpec& spec, const ParamValue& value) override
	{
		const ofxgrip::ParamHandle param = handle(spec);
		if (!param) {
			return missing(spec);
		}
		// As the host's own controls do, a write adds a keyframe only to a parameter that has some.
		unsigned keys = 0;
		const bool animated = spec.animates && owner_.ImageEffect::params().keyCount(param, keys).ok() && keys > 0;
		return owner_.ImageEffect::params().write(param.id, animated ? std::optional<Time>(now()) : std::nullopt, ParameterMap::toHost(spec, value, grid()));
	}
	// An input clip has no look to change.
	Error setHidden(const ParamSpec& spec, bool hidden) override
	{
		if (spec.type == ParamType::Arbitrary) {
			// The value itself stays hidden. The user sees the switch of its control.
			const BooleanParam* panel = owner_.map_.panelSwitch(spec.id);
			return panel != nullptr ? owner_.ImageEffect::params().setSecret(*panel, hidden) : Error::none();
		}
		return handle(spec) ? owner_.ImageEffect::params().setSecret(handle(spec), hidden) : Error::none();
	}
	Error setEnabled(const ParamSpec& spec, bool enabled) override { return handle(spec) ? owner_.ImageEffect::params().setEnabled(handle(spec), enabled) : Error::none(); }
	Error setName(const ParamSpec& spec, const std::string& name) override { return handle(spec) ? owner_.ImageEffect::params().setLabel(handle(spec), name) : Error::none(); }
	Result<std::vector<HostTime>> keyTimes(const ParamSpec& spec) override
	{
		std::vector<Time> frames;
		if (Error error = owner_.ImageEffect::params().keyTimes(handle(spec), frames)) {
			return error;
		}
		std::vector<HostTime> out;
		for (const Time frame : frames) {
			out.push_back(HostTime::ofFrames(frame, frameRate()));
		}
		return out;
	}
	HostTime currentTime() const override { return HostTime::ofFrames(now(), frameRate()); }
	Rational frameRate() const override { return exactFrameRate(owner_.host().time().frameRate()); }
	HostTime duration() const override { return HostTime::ofFrames(owner_.host().time().effectDuration(), frameRate()); }
	double pixelAspect() const override { return owner_.clip(kClipSource).pixelAspect(); }
	void showMessage(std::string text) override { owner_.host().feedback().message(MessageKind::Message, "aegrip", text); }

	ParamHost& params() override { return *this; }
	const aegrip::Instance& instance() override { return *owner_.data_; }
	aegrip::Instance& editInstance() override
	{
		// The first change makes a duplicated effect its own.
		owner_.data_->takeOwnId();
		return *owner_.data_;
	}

	/*! States the time of a change while the object lives. */
	class At {
	public:
		At(Live& live, Time time) : live_(live) { live_.changeTime_ = time; }
		~At() { live_.changeTime_.reset(); }
		At(const At&) = delete;
		At& operator=(const At&) = delete;

	private:
		Live& live_;
	};

private:
	Time now() const { return changeTime_.value_or(owner_.host().time().currentTime()); }
	ofxgrip::ParamHandle handle(const ParamSpec& spec) const { return {ParameterMap::nameOf(spec.id), owner_.map_.nativeId(spec.id)}; }
	static Error missing(const ParamSpec& spec) { return Error::make(ErrorCode::MissingHostFeature, "The application does not support this change.", "the host has no such parameter").with("parameter", spec.name); }
	Error read(const ParamSpec& spec, std::optional<Time> time, ParamValue& out) const
	{
		const ofxgrip::ParamHandle param = handle(spec);
		if (!param) {
			return missing(spec);
		}
		Value value;
		if (Error error = owner_.ImageEffect::params().read(param.id, time, value)) {
			return error;
		}
		out = ParameterMap::fromHost(spec, value, grid());
		return Error::none();
	}

	EffectAdapter& owner_;
	HostProfile profile_;
	std::optional<Time> changeTime_;

public:
	UiParameters overlay{owner_.declaration_->params(), *this, ControlPanel::Composition};
	UiParameters panels{owner_.declaration_->params(), *this, ControlPanel::EffectControls};
};

/*! What one `preRender` asks of the host. */
class EffectAdapter::Question final : public PreRenderHost {
public:
	Question(const EffectAdapter& owner, const ofxgrip::RenderSnapshot& snapshot, const LayerGrid& grid, const RenderInfo& info, const Extents& extents)
	: owner_(owner), profile_(owner.host().profile()), snapshot_(snapshot), grid_(grid), info_(info), extents_(extents)
	{
	}
	const HostProfile& profile() const noexcept override { return profile_; }
	Error read(const ParamSpec& spec, HostTime time, ParamValue& out) override
	{
		const ParameterId id = owner_.map_.nativeId(spec.id);
		if (time == info_.time) {
			if (const Value* value = snapshot_.value(id)) {
				out = ParameterMap::fromHost(spec, *value, grid_);
				return Error::none();
			}
		}
		Value value;
		if (Error error = owner_.params().read(id, hostFrames(time, info_.frameRate), value)) {
			return error;
		}
		out = ParameterMap::fromHost(spec, value, grid_);
		return Error::none();
	}
	Result<LayerExtent> checkOut(const LayerCheckout& request) override { return extents_(request); }

private:
	const EffectAdapter& owner_;
	HostProfile profile_;
	const ofxgrip::RenderSnapshot& snapshot_;
	const LayerGrid& grid_;
	const RenderInfo& info_;
	const Extents& extents_;
};

EffectAdapter::EffectAdapter(std::shared_ptr<const EffectDeclaration> declaration) : declaration_(std::move(declaration)), map_(*declaration_) {}

EffectAdapter::~EffectAdapter() = default;

// ---- the description --------------------------------------------------------------------------------

void EffectAdapter::describe(ofxgrip::EffectDescriptor& effect)
{
	registerKernelBackends();
	const EffectDescriptor& descriptor = declaration_->descriptor();
	effect.label = descriptor.name;
	effect.grouping = descriptor.category;
	effect.description = descriptor.about;
	if (!descriptor.supportUrl.empty()) {
		effect.description += (effect.description.empty() ? "" : "\n") + descriptor.supportUrl;
	}
	effect.contexts = {EffectKind::Filter, EffectKind::General};
	effect.depths = {BitDepth::UInt8};
	if (descriptor.depth >= DeepestDepth::Sixteen) {
		effect.depths.push_back(BitDepth::UInt16);
	}
	if (descriptor.depth >= DeepestDepth::Float) {
		effect.depths.push_back(BitDepth::Float);
	}
	effect.threadSafety = descriptor.multiFrameRendering ? ThreadSafety::FullySafe : ThreadSafety::Unsafe;
	effect.temporalAccess = descriptor.readsOtherTimes;
	effect.overlay = hasOverlay(*declaration_);

	const std::vector<const FrameKernel*>& kernels = declaration_->kernels();
	const auto runs = [&](GpuApi api) {
		return descriptor.rendersOnGpu && !kernels.empty() && std::all_of(kernels.begin(), kernels.end(), [&](const FrameKernel* kernel) { return kernel->loadsOn(api, effect.log); });
	};
	effect.metalRender = runs(GpuApi::Metal);
	effect.cudaRender = runs(GpuApi::Cuda);
	effect.openCLRender = runs(GpuApi::OpenCL);

	if (effect.log == nullptr) {
		return;
	}
	if (descriptor.rendersOnGpu && kernels.empty()) {
		effect.log->warning("The effect renders on the GPU and has no FrameKernel member, so it declares the CPU only");
	}
	for (const ParamSpec& spec : declaration_->params().specs()) {
		if (spec.type == ParamType::Path) {
			effect.log->warning("OpenFX has no masks, so the path parameter " + spec.name + " is left out and reads as empty");
		}
	}
}

void EffectAdapter::describeInContext(ContextDescriptor& context)
{
	const EffectDescriptor& descriptor = declaration_->descriptor();
	if (context.context() == EffectKind::General) {
		context.addClip(kClipSource);
	}
	context.clip(kClipSource).components({Components::RGBA}).temporalAccess(descriptor.readsOtherTimes);
	context.outputComponents({Components::RGBA});
	map_.declare(context);
	for (const auto& add : descriptor.components) {
		add(context);
	}
	UnpremultiplyOptions straight;
	straight.clips = context.clipNames();
	straight.parameter = false;
	context.add<Unpremultiply>(std::move(straight));
	context.add<InstanceKeeper>(*this);
}

std::optional<ClipPreferences> EffectAdapter::clipPreferences()
{
	if (!declaration_->descriptor().variesOverTime) {
		return std::nullopt;
	}
	ClipPreferences preferences;
	preferences.frameVarying = true;
	return preferences;
}

// ---- the instance -----------------------------------------------------------------------------------

Error EffectAdapter::created()
{
	const Effect& effect = declaration_->effect();
	live_ = std::make_unique<Live>(*this);
	const std::shared_ptr<const FlatType>& type = declaration_->descriptor().sequenceType;
	Bytes bytes;
	const bool stored = host().state().load(kInstanceKey, bytes).ok();
	Error problem;
	data_.emplace(stored ? aegrip::Instance::restore(bytes, type, &problem) : aegrip::Instance::create(type));
	if (problem) {
		host().log().warning("The effect's data was not read: " + problem.describe());
	}
	if (Error error = writeOldProjectValues()) {
		host().log().warning("A parameter that is new since the project was saved kept its default: " + error.describe());
	}
	if (Error error = stored ? effect.sequenceRestored(*data_) : effect.sequenceCreated(*data_)) {
		return error;
	}
	publish();
	updateAppearance();
	return Error::none();
}

void EffectAdapter::destroyed() noexcept
{
	if (!data_) {
		return;
	}
	try {
		declaration_->effect().sequenceDestroyed(*data_);
	} catch (const std::exception& failure) {
		host().log().error(std::string("The effect failed as its instance ended: ") + failure.what());
	}
}

Error EffectAdapter::writeOldProjectValues()
{
	Bytes bytes;
	const bool stored = host().state().load(kKnownParamsKey, bytes).ok();
	std::set<ParameterId> known;
	ByteReader reader(bytes);
	std::uint32_t id = 0;
	while (stored && !reader.done() && reader.u32(id)) {
		known.insert(id);
	}
	Error problem;
	Bytes current;
	ByteWriter writer(current);
	const LayerGrid grid = live_->grid();
	const Point2D size{static_cast<double>(grid.width()), static_cast<double>(grid.height())};
	for (const ParamSpec& spec : declaration_->params().specs()) {
		if (!spec.hasValue()) {
			continue;
		}
		writer.u32(spec.id);
		if (!stored || known.count(spec.id) != 0 || !spec.oldProjectValue || map_.nativeId(spec.id) == kParameterIdNone) {
			continue;
		}
		ParamValue value = *spec.oldProjectValue;
		if (spec.type != ParamType::Arbitrary) {
			// The value has the units of a default.
			ParamSpec old = spec;
			old.defaultValue = value.value;
			value = old.initialValue(size);
		}
		if (Error error = live_->write(spec, value)) {
			problem = error;
		}
	}
	if (stored && current == bytes) {
		return problem;
	}
	const Error saved = host().state().store(kKnownParamsKey, current);
	return problem ? problem : saved;
}

Error EffectAdapter::changed(const InstanceChangedArgs& change)
{
	const Live::At at(*live_, change.time);
	if (change.reason == ChangeReason::UserEdited) {
		data_->takeOwnId();
		const ParamSpec* spec = map_.find(change.name);
		Error error;
		if (map_.options() && change.name == map_.options().name) {
			error = declaration_->effect().options(*data_);
		} else if (spec != nullptr && (spec->notifies || spec->type == ParamType::Button)) {
			ParamChange edit(spec->id, *data_, declaration_->params(), *live_);
			error = declaration_->effect().paramChanged(edit);
		}
		publish();
		if (error) {
			return error;
		}
	}
	updateAppearance();
	return Error::none();
}

void EffectAdapter::updateAppearance()
{
	if (!declaration_->descriptor().updatesParameterUI) {
		return;
	}
	ParamAppearance appearance(declaration_->params(), *live_);
	if (Error error = declaration_->effect().updateParamsUI(appearance, *data_)) {
		host().log().warning("The parameters' look was not updated: " + error.describe());
	}
}

void EffectAdapter::publish()
{
	InstanceView view = data_->view();
	const std::lock_guard lock(publishedMutex_);
	published_ = std::move(view);
}

Error EffectAdapter::saveInstance()
{
	if (!data_) {
		return Error::none();
	}
	publish();
	Bytes bytes = data_->flatten();
	if (bytes == saved_) {
		return Error::none();
	}
	if (Error error = host().state().store(kInstanceKey, bytes)) {
		return error;
	}
	saved_ = std::move(bytes);
	return Error::none();
}

// ---- the regions and the frames ---------------------------------------------------------------------

bool EffectAdapter::expands() const
{
	return declaration_->descriptor().expandsOutput && HostProfile(host().profile()).supports(Capability::OutputLargerThanLayer);
}

RectD EffectAdapter::layerAt(Time time) const
{
	return clip(kClipSource).regionOfDefinition(time).value_or(projectRegion(host()));
}

LayerGrid EffectAdapter::gridAt(Time time, Point2D scale) const
{
	return {layerAt(time), scale, clip(kClipSource).pixelAspect()};
}

RenderInfo EffectAdapter::infoOf(const ofxgrip::RenderInfo& frame, const LayerGrid& grid) const
{
	RenderInfo info;
	info.frameRate = exactFrameRate(frame.frameRate);
	info.time = HostTime::ofFrames(frame.time, info.frameRate);
	info.duration = HostTime::ofFrames(frame.effectDuration, info.frameRate);
	info.layerWidth = grid.width();
	info.layerHeight = grid.height();
	info.requested = grid.layerRect();
	info.downsample = frame.renderScale;
	info.pixelAspect = clip(kClipSource).pixelAspect();
	info.field = frame.field;
	info.depth = clip(kClipSource).depth();
	info.draft = frame.draft;
	return info;
}

std::string EffectAdapter::clipOf(const LayerCheckout& checkout, const std::function<bool(const std::string&)>& hasImage) const
{
	if (checkout.layer == kParameterIdRoot) {
		return kClipSource;
	}
	std::string name = ParameterMap::nameOf(checkout.layer);
	const ParamSpec* spec = declaration_->params().find(checkout.layer);
	return spec != nullptr && spec->layer == LayerDefault::Self && !hasImage(name) ? kClipSource : name;
}

EffectAdapter::Extents EffectAdapter::statedExtents(const LayerGrid& grid, const RenderInfo& info, Time time) const
{
	return [this, &grid, &info, time](const LayerCheckout& checkout) {
		const Time at = checkout.time == info.time ? time : hostFrames(checkout.time, info.frameRate);
		const std::string name = clipOf(checkout, [&](const std::string& clipName) { return clip(clipName).regionOfDefinition(at).has_value(); });
		LayerExtent extent;
		if (const std::optional<RectD> region = clip(name).regionOfDefinition(at)) {
			extent.connected = true;
			extent.largest = grid.fromCanonical(*region);
			extent.available = checkout.area.intersect(extent.largest);
		}
		return extent;
	};
}

std::shared_ptr<const RenderSnapshot> EffectAdapter::ask(const ofxgrip::RenderSnapshot& snapshot, const LayerGrid& grid, const RenderInfo& info, const Extents& extents)
{
	InstanceView instance;
	{
		const std::lock_guard lock(publishedMutex_);
		instance = published_;
	}
	Question question(*this, snapshot, grid, info, extents);
	Result<std::shared_ptr<const RenderSnapshot>> answer = PreRender::run(*declaration_, instance, info, question);
	if (!answer.ok()) {
		fail(answer.error());
	}
	return answer.value();
}

std::optional<RectD> EffectAdapter::regionOfDefinition(const RegionArgs& args, const ofxgrip::RenderSnapshot& snapshot)
{
	const RectD layer = layerAt(args.time);
	if (!expands()) {
		return layer;
	}
	const LayerGrid grid = gridAt(args.time, args.renderScale);
	const RenderInfo info = infoOf(snapshot.info(), grid);
	const PixelRect largest = ask(snapshot, grid, info, statedExtents(grid, info, args.time))->largestResult();
	return largest == grid.layerRect() || largest.empty() ? layer : grid.toCanonical(largest);
}

std::optional<ClipRegions> EffectAdapter::regionsOfInterest(const RegionArgs& args, const ofxgrip::RenderSnapshot& snapshot)
{
	const LayerGrid grid = gridAt(args.time, args.renderScale);
	RenderInfo info = infoOf(snapshot.info(), grid);
	info.requested = grid.fromCanonical(args.regionOfInterest);
	if (!expands()) {
		info.requested = info.requested.intersect(grid.layerRect());
	}
	std::map<std::string, PixelRect> areas;
	const Extents stated = statedExtents(grid, info, args.time);
	const std::shared_ptr<const RenderSnapshot> answer = ask(snapshot, grid, info, stated);
	for (const LayerCheckout& checkout : answer->layers()) {
		const std::string name = clipOf(checkout, [&](const std::string& clipName) { return clip(clipName).regionOfDefinition(args.time).has_value(); });
		PixelRect& area = areas[name];
		area = area.unite(checkout.extent.available);
	}
	ClipRegions regions;
	for (const auto& [name, area] : areas) {
		if (!area.empty()) {
			regions[name] = grid.toCanonical(area);
		}
	}
	return regions;
}

std::optional<ClipFrames> EffectAdapter::framesNeeded(Time time, const ofxgrip::RenderSnapshot& snapshot)
{
	if (!declaration_->descriptor().readsOtherTimes) {
		return std::nullopt;
	}
	const LayerGrid grid = gridAt(time, snapshot.info().renderScale);
	const RenderInfo info = infoOf(snapshot.info(), grid);
	std::map<std::string, std::set<Time>> times;
	const std::shared_ptr<const RenderSnapshot> answer = ask(snapshot, grid, info, statedExtents(grid, info, time));
	for (const LayerCheckout& checkout : answer->layers()) {
		const Time at = checkout.time == info.time ? time : hostFrames(checkout.time, info.frameRate);
		times[clipOf(checkout, [&](const std::string& name) { return clip(name).regionOfDefinition(at).has_value(); })].insert(at);
	}
	ClipFrames frames;
	for (const auto& [name, wanted] : times) {
		for (const Time at : wanted) {
			frames[name].push_back({at, at});
		}
	}
	return frames;
}

// ---- the render -------------------------------------------------------------------------------------

Error EffectAdapter::render(ofxgrip::RenderFrame& frame)
{
	if (frame.args.openGLEnabled) {
		return Error::make(ErrorCode::Unsupported, "The effect has no OpenGL render");
	}
	const auto descOf = [](const InputImage& image) -> const ImageDesc& { return image.isGpu() ? image.gpu.desc : image.view.desc; };
	const InputImage* source = frame.input(kClipSource);
	const bool hasSource = source != nullptr && source->connected;
	const LayerGrid grid = hasSource ? LayerGrid::ofPixels(descOf(*source).regionOfDefinition, frame.args.renderScale, descOf(*source).pixelAspect) : gridAt(frame.args.time, frame.args.renderScale);

	RenderInfo info = infoOf(frame.snapshot.info(), grid);
	info.depth = frame.outputIsGpu() ? frame.outputGpu.desc.depth : frame.output.desc.depth;
	info.gpu = frame.outputIsGpu();
	info.requested = grid.fromPixels(frame.args.renderWindow);
	if (!expands()) {
		info.requested = info.requested.intersect(grid.layerRect());
	}

	const auto imageOf = [&](const LayerCheckout& checkout) -> const InputImage* {
		const Time at = checkout.time == info.time ? frame.args.time : hostFrames(checkout.time, info.frameRate);
		const auto connected = [&](const std::string& name) {
			const InputImage* image = frame.inputAt(name, at);
			return image != nullptr && image->connected ? image : nullptr;
		};
		return connected(clipOf(checkout, [&](const std::string& name) { return connected(name) != nullptr; }));
	};
	const Extents extents = [&](const LayerCheckout& checkout) {
		LayerExtent extent;
		if (const InputImage* image = imageOf(checkout)) {
			extent.connected = true;
			extent.largest = grid.fromPixels(descOf(*image).regionOfDefinition);
			extent.available = checkout.area.intersect(extent.largest);
		}
		return extent;
	};
	const std::shared_ptr<const RenderSnapshot> snapshot = ask(frame.snapshot, grid, info, extents);
	return RenderFrame::run(*declaration_, *snapshot, HostProfile(host().profile()), grid, frame, host().log(), imageOf);
}

// ---- values and controls ----------------------------------------------------------------------------

std::string EffectAdapter::interpolateCustom(const ParamDeclaration& param, const std::string& left, const std::string& right, double amount, Time time)
{
	const ParamSpec* spec = map_.find(param.name);
	if (spec == nullptr || spec->type != ParamType::Arbitrary) {
		return ImageEffect::interpolateCustom(param, left, right, amount, time);
	}
	const std::shared_ptr<const void> a = ParameterMap::arbitraryOf(*spec, left);
	const std::shared_ptr<const void> b = ParameterMap::arbitraryOf(*spec, right);
	if (a == nullptr || b == nullptr) {
		return amount < 1 ? left : right;
	}
	return ParameterMap::textOf(*spec, spec->arbitrary->interpolate(a.get(), b.get(), std::clamp(amount, 0.0, 1.0)).get());
}

std::unique_ptr<OverlayControl> EffectAdapter::createOverlay(OverlayParameters& parameters)
{
	return makeOverlay(*declaration_, map_, parameters, live_->overlay, live_->panels);
}

OFXGRIP_AEGRIP_NAMESPACE_END
