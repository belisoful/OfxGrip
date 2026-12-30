// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "EffectAdapter.hpp"

#include "InputFrames.hpp"
#include "Overlays.hpp"

#include <ofxgrip/adapters/aegrip/FrameKernel.hpp>
#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/ofx/api/Names.hpp>
#include <ofxgrip/ofx/archetypes/KernelProgram.hpp>
#include <ofxgrip/ofx/components/Unpremultiply.hpp>
#include <ofxgrip/ofx/effect/Lowering.hpp>
#include <ofxgrip/ofx/effect/RenderStage.hpp>
#include <ofxgrip/ofx/features/InstanceTracker.hpp>

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

constexpr std::string_view kInstanceKey = "aegrip.instance";
constexpr std::string_view kKnownParamsKey = "aegrip.params";

/*! Starts the instance's data before every other component, and saves it whenever the framework saves the
    state. */
class InstanceKeeper final : public Component {
public:
	explicit InstanceKeeper(EffectAdapter& owner) : owner_(owner) {}
	int priority() const noexcept override { return kPriorityFirst - 1; }
	Error created(ImageEffect&) override { return owner_.startInstance(); }
	Error flush(ImageEffect&) override { return owner_.saveInstance(); }
	Error syncPrivateData(ImageEffect&) override { return owner_.saveInstance(); }

private:
	EffectAdapter& owner_;
};

[[noreturn]] void fail(Error error)
{
	throw OfxGripException(std::move(error));
}

/*! The statements of a descriptor that OpenFX has no use for. */
std::string idleStatements(const EffectDescriptor& descriptor)
{
	std::string out;
	const auto add = [&out](bool stated, const char* name) {
		if (stated) {
			out += (out.empty() ? "" : ", ") + std::string(name);
		}
	};
	add(descriptor.everyPixelIndependent, "everyPixelIndependent");
	add(descriptor.readsTransparentPixels, "readsTransparentPixels");
	add(descriptor.mixesDependencies, "mixesDependencies");
	add(descriptor.readsCamera, "readsCamera");
	add(descriptor.readsLights, "readsLights");
	add(descriptor.readsClip, "readsClip");
	add(descriptor.externalDependencies, "externalDependencies");
	add(descriptor.dynamicFlags && !descriptor.variesOverTime, "dynamicFlags");
	return out;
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
		if (spec.type == ParamType::Path || (spec.type == ParamType::Arbitrary && !spec.isText())) {
			// The value itself stays hidden. The user sees the switch of its control.
			const BooleanParam* panel = owner_.map_.panelSwitch(spec.id);
			return panel != nullptr ? owner_.ImageEffect::params().setSecret(*panel, hidden) : Error::none();
		}
		if (!handle(spec)) {
			return Error::none();
		}
		if (!owner_.host().profile().has(Quirk::SecretIsPermanent)) {
			return owner_.ImageEffect::params().setSecret(handle(spec), hidden);
		}
		// Q-NUKE-010: the secret flag cannot change after the description. A hidden parameter is disabled.
		Look& look = looks_[spec.id];
		look.hidden = hidden;
		return owner_.ImageEffect::params().setEnabled(handle(spec), look.enabled && !look.hidden);
	}
	Error setEnabled(const ParamSpec& spec, bool enabled) override
	{
		if (!handle(spec)) {
			return Error::none();
		}
		Look& look = looks_[spec.id];
		look.enabled = enabled;
		return owner_.ImageEffect::params().setEnabled(handle(spec), look.enabled && !look.hidden);
	}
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
	Error setEntries(const ParamSpec& spec, const std::vector<PopupEntry>& entries) override
	{
		if (!handle(spec)) {
			return Error::none();
		}
		if (owner_.host().profile().has(Quirk::NoDynamicChoices)) {
			return Error::make(ErrorCode::MissingHostFeature, "The application does not support this change.", "the host keeps the first entries of a menu (Q-RESOLVE-021)").with("parameter", spec.name);
		}
		std::vector<ChoiceEntry> options;
		for (const PopupEntry& entry : entries) {
			if (!entry.isSeparator()) {
				options.push_back({entry.label, {}, std::nullopt});
			}
		}
		return owner_.ImageEffect::params().setOptions(handle(spec), options);
	}
	Error editKeys(const ParamSpec& spec, const ParamKeyEdit& edit) override
	{
		const ofxgrip::ParamHandle param = handle(spec);
		if (!param) {
			return missing(spec);
		}
		ParamSet& params = owner_.ImageEffect::params();
		if (!paramAnimates(*params.declaration(param.id), owner_.host().profile())) {
			return Error::make(ErrorCode::MissingHostFeature, "The application does not support this change.", "the host does not animate this parameter type").with("parameter", spec.name);
		}
		const ParamSet::Edit undo(params, spec.name);
		std::vector<Time> removed;
		if (Error error = edit.removesAll ? params.deleteAllKeys(param) : params.keyTimes(param, removed)) {
			return error;
		}
		std::erase_if(removed, [&](Time key) { return std::none_of(edit.removed.begin(), edit.removed.end(), [&](HostTime time) { return std::abs(hostFrames(time, frameRate()) - key) < 1e-6; }); });
		for (const Time key : removed) {
			if (Error error = params.deleteKey(param, key)) {
				return error;
			}
		}
		for (const ParamKey& key : edit.written) {
			if (Error error = params.write(param.id, hostFrames(key.time, frameRate()), ParameterMap::toHost(spec, key.value, grid()))) {
				return error;
			}
		}
		return Error::none();
	}
	Error movePlayhead(HostTime time) override { return owner_.host().time().movePlayhead(hostFrames(time, frameRate())); }
	Result<std::vector<HostTime>> effectStarts() override
	{
		std::vector<HostTime> starts;
		for (ImageEffect* other : InstanceRegistry::shared().instances(owner_.trackerKey())) {
			starts.push_back(HostTime::ofFrames(other->host().time().timeBounds().first, frameRate()));
		}
		std::sort(starts.begin(), starts.end());
		return starts;
	}
	Result<std::optional<RGB>> pickColor(const std::string& title, const RGB& start) override
	{
		const EffectLock::HostCall waiting(owner_.host().effectLock());
		return ParamHost::pickColor(title, start);
	}
	HostTime currentTime() const override { return HostTime::ofFrames(now(), frameRate()); }
	Rational frameRate() const override { return exactFrameRate(owner_.host().time().frameRate()); }
	HostTime duration() const override { return HostTime::ofFrames(owner_.host().time().effectDuration(), frameRate()); }
	double pixelAspect() const override { return owner_.clip(kClipSource).pixelAspect(); }
	void showMessage(std::string text) override { owner_.host().feedback().message(MessageKind::Message, "aegrip", text); }
	/*! Shows why an action of the user failed. After Effects shows the error an effect returns, and an
	    OpenFX host shows nothing. */
	void showError(const Error& error)
	{
		if (error.isCancellation() || error.message().empty()) {
			return;
		}
		const std::string detail = error.developerMessage().empty() ? std::string() : " (" + error.developerMessage() + ")";
		owner_.host().feedback().message(MessageKind::Error, "aegrip", owner_.declaration_->descriptor().name + ": " + error.message() + detail);
	}
	Error readInput(HostTime time, const InputUse& use) override { return readInputFrame(owner_, hostFrames(time, frameRate()), use); }
	std::unique_ptr<ProgressDialog> startProgress(const std::string& title) override { return newProgressDialog(owner_, title); }
	ImageEffect* native() const noexcept override { return &owner_; }

	ParamHost& params() override { return *this; }
	const aegrip::Instance& instance() override { return *owner_.data_; }
	aegrip::Instance& editInstance() override
	{
		// The first change makes a duplicated effect its own.
		owner_.takeOwnId();
		return *owner_.data_;
	}
	Error controlWrites(ParameterId id) override
	{
		ParamWriter writer(owner_.declaration_->params(), *this);
		return owner_.declaration_->controlWrites(id, writer);
	}
	void pointMoved(ParameterId id) override
	{
		const ParamSpec* spec = owner_.declaration_->params().find(id);
		if (spec == nullptr || !spec->notifies) {
			return;
		}
		Error error;
		owner_.edit(id, now(), [&](ParamChange& change) { error = owner_.declaration_->paramChanged(change); });
		if (error) {
			owner_.host().log().warning("The effect did not take the change of " + spec->name + ": " + error.describe());
		}
		owner_.updateAppearance();
	}

	/*! A parameter as the host has it, or an empty handle. */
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
		out = owner_.fromHost(spec, value, grid());
		return Error::none();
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
	/*! What the effect asked for. Only a host whose secret flag is fixed keeps `hidden` here. */
	struct Look {
		bool hidden{false};
		bool enabled{true};
	};

	EffectAdapter& owner_;
	HostProfile profile_;
	std::optional<Time> changeTime_;
	std::map<ParameterId, Look> looks_;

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
				out = owner_.fromHost(spec, *value, grid_);
				return Error::none();
			}
		}
		Value value;
		if (Error error = owner_.params().read(id, hostFrames(time, info_.frameRate), value)) {
			return error;
		}
		out = owner_.fromHost(spec, value, grid_);
		return Error::none();
	}
	Result<LayerExtent> checkOut(const LayerCheckout& request) override { return extents_(request); }
	Result<PathData> readPath(const ParamSpec& spec, HostTime time) override
	{
		const ParameterId id = owner_.map_.nativeId(spec.id);
		if (id == kParameterIdNone) {
			return PathData{};
		}
		if (const Value* kept = time == info_.time ? snapshot_.value(id) : nullptr) {
			return ParameterMap::pathFromHost(*kept, grid_);
		}
		Value value;
		if (Error error = owner_.params().read(id, hostFrames(time, info_.frameRate), value)) {
			return error;
		}
		return ParameterMap::pathFromHost(value, grid_);
	}
	const ofxgrip::RenderSnapshot* native() const noexcept override { return &snapshot_; }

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
		// After Effects has no half floats, so an effect may take every depth but `Float` for an integer
		// one and cut the values off at 0 and 1. The host converts half floats instead.
		effect.depths.push_back(BitDepth::Float);
	}
	effect.threadSafety = descriptor.multiFrameRendering ? ThreadSafety::FullySafe : ThreadSafety::Unsafe;
	effect.temporalAccess = descriptor.readsOtherTimes;
	effect.overlay = hasOverlay(*declaration_);

	const std::vector<const FrameKernel*>& kernels = declaration_->kernels();
	const bool hasKernel = !kernels.empty() || !descriptor.gpuRenderers.empty();
	const auto runs = [&](GpuApi api) {
		// Without a kernel the effect draws with the frame's own functions, such as `drawTransformed`.
		return descriptor.rendersOnGpu && (hasKernel || renderStageRunsOn(api)) && std::all_of(kernels.begin(), kernels.end(), [&](const FrameKernel* kernel) { return kernel->loadsOn(api, effect.log); }) &&
		       std::all_of(descriptor.gpuRenderers.begin(), descriptor.gpuRenderers.end(), [&](const auto& renders) { return renders(api, effect.log); });
	};
	effect.metalRender = runs(GpuApi::Metal);
	effect.cudaRender = runs(GpuApi::Cuda);
	effect.openCLRender = runs(GpuApi::OpenCL);

	if (descriptor.dynamicFlags && descriptor.variesOverTime) {
		for (const ParamSpec& spec : declaration_->params().specs()) {
			if (spec.hasValue()) {
				effect.clipPreferencesParams.push_back(ParameterMap::nameOf(spec.id));
			}
		}
	}

	if (effect.log == nullptr) {
		return;
	}
	if (const std::string idle = idleStatements(descriptor); !idle.empty()) {
		effect.log->info("OpenFX has no counterpart for these statements of the effect, so they change nothing: " + idle);
	}
	for (const ParamSpec& spec : declaration_->params().specs()) {
		if (spec.isText() && spec.hasControl()) {
			effect.log->info("The host's own text field edits " + spec.name + ", so the effect's control is not made");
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
	context.add<ofxgrip::InstanceTracker>(trackerKey());
}

std::optional<ClipPreferences> EffectAdapter::clipPreferences()
{
	if (!variesOverTime()) {
		return std::nullopt;
	}
	ClipPreferences preferences;
	preferences.frameVarying = true;
	return preferences;
}

bool EffectAdapter::variesOverTime()
{
	const EffectDescriptor& descriptor = declaration_->descriptor();
	// The host asks once for every time, so the values of one time answer only for parameters without
	// keyframes.
	const auto animated = [this](const ParamSpec& spec) { return !keyframes(spec).empty(); };
	const std::deque<ParamSpec>& specs = declaration_->params().specs();
	if (!descriptor.variesOverTime || !descriptor.dynamicFlags || live_ == nullptr || std::any_of(specs.begin(), specs.end(), animated)) {
		return descriptor.variesOverTime;
	}
	DynamicFlags flags{descriptor.readsOtherTimes, descriptor.variesOverTime, descriptor.everyPixelIndependent, descriptor.readsTransparentPixels};
	if (Error error = declaration_->effect().dynamicFlags(ParamReader(declaration_->params(), *live_), flags)) {
		host().log().warning("The effect did not state its flags, so the declared ones stand: " + error.describe());
		return true;
	}
	return flags.variesOverTime;
}

// ---- the instance -----------------------------------------------------------------------------------

Error EffectAdapter::created()
{
	if (Error error = stored_ ? declaration_->sequenceRestored(*data_) : declaration_->sequenceCreated(*data_)) {
		return error;
	}
	publish();
	updateAppearance();
	return Error::none();
}

Error EffectAdapter::startInstance()
{
	live_ = std::make_unique<Live>(*this);
	const std::shared_ptr<const FlatType>& type = declaration_->descriptor().sequenceType;
	Bytes bytes;
	stored_ = host().state().load(kInstanceKey, bytes).ok();
	Error problem;
	data_.emplace(stored_ ? aegrip::Instance::restore(bytes, type, &problem) : aegrip::Instance::create(type));
	ids_->take(data_->id());
	if (problem) {
		host().log().warning("The effect's data was not read: " + problem.describe());
	}
	if (Error error = writeOldProjectValues()) {
		host().log().warning("A parameter that is new since the project was saved kept its default: " + error.describe());
	}
	publish();
	return Error::none();
}

ParamHost& EffectAdapter::paramHost() noexcept
{
	return *live_;
}

void EffectAdapter::edit(ParameterId id, Time time, const std::function<void(ParamChange& change)>& work)
{
	const Live::At at(*live_, time);
	takeOwnId();
	ParamChange change(id, *data_, declaration_->params(), *live_);
	work(change);
	publish();
}

Error EffectAdapter::readFrame(const ParamSpec& spec, Time frame, ParamValue& out)
{
	return live_->read(spec, frame, out);
}

Error EffectAdapter::writeKeyframe(const ParamSpec& spec, Time frame, const ParamValue& value)
{
	const ofxgrip::ParamHandle param = live_->handle(spec);
	return param ? params().write(param.id, frame, ParameterMap::toHost(spec, value, live_->grid())) : Live::missing(spec);
}

std::vector<Time> EffectAdapter::keyframes(const ParamSpec& spec)
{
	std::vector<Time> frames;
	const ofxgrip::ParamHandle param = live_->handle(spec);
	if (param && spec.animates && params().keyTimes(param, frames)) {
		frames.clear();
	}
	return frames;
}

void EffectAdapter::destroyed() noexcept
{
	if (!data_) {
		return;
	}
	try {
		declaration_->sequenceDestroyed(*data_);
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
		takeOwnId();
		const ParamSpec* spec = map_.find(change.name);
		Error error;
		if (map_.options() && change.name == map_.options().name) {
			std::string message;
			error = declaration_->effect().options(*data_, message);
			if (!message.empty()) {
				live_->showMessage(std::move(message));
			}
		} else if (spec != nullptr && (spec->notifies || spec->type == ParamType::Button)) {
			ParamChange edit(spec->id, *data_, declaration_->params(), *live_);
			error = declaration_->paramChanged(edit);
		}
		publish();
		if (error) {
			live_->showError(error);
			return error;
		}
	}
	updateAppearance();
	return Error::none();
}

void EffectAdapter::takeOwnId()
{
	const std::string former = data_->id();
	data_->takeOwnId();
	if (data_->id() != former) {
		ids_->take(data_->id());
		declaration_->sequenceRenamed(former, *data_);
	}
}

ParamValue EffectAdapter::fromHost(const ParamSpec& spec, const Value& value, const LayerGrid& grid) const
{
	ParamValue out = ParameterMap::fromHost(spec, value, grid);
	if (spec.type == ParamType::Popup && out.value.as<int>() == 0) {
		host().logOnce("The parameter " + spec.name + " has no entry at the index " + std::to_string(value.toInt()) + ". Its default entry stands in.");
		out.value = spec.defaultValue;
	}
	return out;
}

void EffectAdapter::updateAppearance()
{
	if (!declaration_->descriptor().updatesParameterUI) {
		return;
	}
	ParamAppearance appearance(declaration_->params(), *live_);
	// The look is updated after each change, so a problem that stays is logged once.
	const Error error = declaration_->updateParamsUI(appearance, *data_);
	std::string problem = error ? error.describe() : std::string();
	if (!problem.empty() && problem != lookProblem_) {
		host().log().warning("Part of the parameters' look was not updated: " + problem);
	}
	lookProblem_ = std::move(problem);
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
	return makeOverlay(*declaration_, map_, parameters, *live_, live_->overlay, live_->panels);
}

OFXGRIP_AEGRIP_NAMESPACE_END
