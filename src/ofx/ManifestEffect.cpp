// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "ManifestEffect.hpp"

#include "effect/InstanceActions.hpp"
#include "features/SceneReading.hpp"

#include <ofxgrip/core/SceneExtension.hpp>
#include <ofxgrip/ofx/Descriptor.hpp>
#include <ofxgrip/ofx/Effect.hpp>
#include <ofxgrip/ofx/RenderWatermark.hpp>

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

namespace {

void throwIf(const Error& e)
{
	if (e) {
		throw OfxGripException(e);
	}
}

ChangeEvent changeEvent(Effect& effect, EventId id, const InstanceChangedArgs& change)
{
	const ParameterId parameter = change.isClip ? kParameterIdNone : effect.services().parameters().idForKey(change.name);
	ChangeEvent event(id, parameter, change.name, change.time, change.reason);
	event.renderScale = change.renderScale;
	return event;
}

}  // namespace

// ---- EventBusComponent --------------------------------------------------------------------------

EventBusComponent::EventBusComponent(Effect& effect, std::vector<ManifestFeature> features) : effect_(effect), features_(std::move(features))
{
	for (const ManifestFeature& feature : features_) {
		for (const auto& [event, priority] : feature.places) {
			placed_[event].emplace_back(priority, feature.component.get());
		}
	}
	for (auto& [event, placed] : placed_) {
		std::stable_sort(placed.begin(), placed.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
	}
}

Error EventBusComponent::post(EventId id)
{
	PlainEvent event(id);
	return effect_.bus().post(event);
}

template <typename Run>
Error EventBusComponent::deliver(Event& event, const Run& run)
{
	Error failed;
	PriorityRange observers;
	const auto post = [&] {
		if (!event.vetoed()) {
			effect_.bus().post(event, false, observers);
		}
	};
	if (const auto placed = placed_.find(event.id); placed != placed_.end()) {
		for (const auto& [priority, component] : placed->second) {
			if (priority > observers.first) {
				observers.last = priority - 1;
				post();
			}
			const Error e = run(*component);
			failed = failed ? failed : e;
			observers.first = priority;
		}
	}
	observers.last = PriorityRange{}.last;
	post();
	return failed;
}

Error EventBusComponent::created(ImageEffect& effect)
{
	effect_.loadExtensions(effect_.extensions());
	PlainEvent event(EventId::CreateInstance);
	if (Error e = deliver(event, [&](Component& feature) { return feature.created(effect); })) {
		effect_.services().log().error("A feature did not start: " + e.describe());
	}
	return Error::none();
}

void EventBusComponent::destroyed(ImageEffect& effect) noexcept
{
	PlainEvent event(EventId::DestroyInstance);
	PriorityRange observers;
	const auto guarded = [this](const auto& work) {
		try {
			work();
		} catch (const std::exception& e) {
			effect_.services().log().error(std::string("An observer of the instance's end threw: ") + e.what());
		} catch (...) {
			effect_.services().log().error("An observer of the instance's end threw an unknown exception");
		}
	};
	const auto post = [&] {
		if (!event.vetoed()) {
			effect_.bus().post(event, true, observers);
		}
	};
	if (const auto placed = placed_.find(event.id); placed != placed_.end()) {
		for (auto feature = placed->second.rbegin(); feature != placed->second.rend(); ++feature) {
			observers.first = feature->first;
			if (observers.first <= observers.last) {
				guarded(post);
			}
			feature->second->destroyed(effect);
			observers.last = feature->first - 1;
		}
	}
	observers.first = PriorityRange{}.first;
	guarded(post);
	guarded([this] { effect_.extensions().unloadAll(); });
}

Error EventBusComponent::changesBegan(ImageEffect&)
{
	return post(EventId::BeginInstanceChanged);
}

Error EventBusComponent::changed(ImageEffect& effect, const InstanceChangedArgs& change)
{
	ChangeEvent event = changeEvent(effect_, EventId::InstanceChanged, change);
	const Error failed = deliver(event, [&](Component& feature) { return feature.changed(effect, change); });
	return event.vetoed() ? event.error : failed;
}

Error EventBusComponent::changesEnded(ImageEffect&)
{
	return post(EventId::EndInstanceChanged);
}

Error EventBusComponent::flush(ImageEffect& effect)
{
	PlainEvent event(EventId::Flush);
	const Error failed = deliver(event, [&](Component& feature) { return feature.flush(effect); });
	return event.vetoed() ? event.error : failed;
}

Error EventBusComponent::syncPrivateData(ImageEffect& effect)
{
	PlainEvent event(EventId::SyncPrivateData);
	return deliver(event, [&](Component& feature) { return feature.syncPrivateData(effect); });
}

void EventBusComponent::purgeCaches(ImageEffect&)
{
	throwIf(post(EventId::PurgeCaches));
}

void EventBusComponent::buildSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder)
{
	SnapshotEvent event(builder);
	(void)deliver(event, [&](Component& feature) {
		feature.buildSnapshot(effect, builder);
		return Error::none();
	});
}

void EventBusComponent::regionOfDefinition(ImageEffect&, const RegionArgs& args, const RenderSnapshot&, std::optional<RectD>& answer)
{
	RegionEvent event(EventId::RegionOfDefinition, args.time, args.renderScale);
	event.handled = answer.has_value();
	event.regionOfDefinition = answer.value_or(RectD{});
	throwIf(effect_.bus().post(event));
	answer = event.handled ? std::optional<RectD>(event.regionOfDefinition) : std::nullopt;
}

void EventBusComponent::regionsOfInterest(ImageEffect&, const RegionArgs& args, const RenderSnapshot&, std::optional<ClipRegions>& answer)
{
	RegionEvent event(EventId::RegionsOfInterest, args.time, args.renderScale);
	event.regionOfInterest = args.regionOfInterest;
	event.handled = answer.has_value();
	event.regions = std::move(answer).value_or(ClipRegions{});
	throwIf(effect_.bus().post(event));
	answer = event.handled ? std::optional<ClipRegions>(std::move(event.regions)) : std::nullopt;
}

void EventBusComponent::framesNeeded(ImageEffect&, Time time, const RenderSnapshot&, std::optional<ClipFrames>& answer)
{
	FramesEvent event(time);
	event.handled = answer.has_value();
	event.frames = std::move(answer).value_or(ClipFrames{});
	throwIf(effect_.bus().post(event));
	answer = event.handled ? std::optional<ClipFrames>(std::move(event.frames)) : std::nullopt;
}

void EventBusComponent::identity(ImageEffect&, const IsIdentityArgs& args, const RenderSnapshot& snapshot, std::optional<Identical>& answer)
{
	IdentityEvent event(args.time, args.renderScale);
	event.sourceTime = snapshot.info().sourceTime.value_or(args.time);
	if (answer) {
		event.identity = true;
		event.clip = answer->clip;
		event.sourceTime = answer->time.value_or(event.sourceTime);
	}
	throwIf(effect_.bus().post(event));
	answer = event.identity ? std::optional<Identical>(Identical{event.clip, event.sourceTime}) : std::nullopt;
}

void EventBusComponent::clipPreferences(ImageEffect&, std::optional<ClipPreferences>& answer)
{
	ClipPreferences preferences = answer.value_or(ClipPreferences{});
	ClipPreferencesEvent event(preferences);
	event.handled = answer.has_value();
	throwIf(effect_.bus().post(event));
	answer = event.handled ? std::optional<ClipPreferences>(std::move(preferences)) : std::nullopt;
}

void EventBusComponent::sequenceBegan(ImageEffect&, const SequenceRenderArgs&)
{
	post(EventId::BeginSequenceRender);
}

void EventBusComponent::sequenceEnded(ImageEffect&, const SequenceRenderArgs&)
{
	post(EventId::EndSequenceRender);
}

Error EventBusComponent::rendered(ImageEffect&, RenderFrame&)
{
	post(EventId::Render);
	return Error::none();
}

// ---- the features -------------------------------------------------------------------------------

namespace {

/*! The parameters behind a manifest, so the `Api…` events fire. */
class ManifestParamAccess final : public ParamAccess {
public:
	explicit ManifestParamAccess(ParameterService& params) : params_(params) {}

	bool has(std::string_view name) const override { return params_.idForKey(name) != kParameterIdNone; }
	std::vector<std::string> names() const override
	{
		std::vector<std::string> names;
		for (const ParameterId id : params_.ids()) {
			if (const ParameterSpec* spec = params_.spec(id); spec != nullptr) {
				names.push_back(spec->key);
			}
		}
		return names;
	}
	Error write(std::string_view name, const Value& value) override { return params_.setCurrent(params_.idForKey(name), value); }
	Error read(std::string_view name, std::optional<Time> time, Value& out) const override
	{
		const ParameterId id = params_.idForKey(name);
		return time ? params_.get(id, *time, out) : params_.getCurrent(id, out);
	}
	/*! Copies the current value. The keyframes stay behind. */
	Error copy(std::string_view to, std::string_view from) override
	{
		Value value;
		if (Error e = params_.getCurrent(params_.idForKey(from), value)) {
			return e;
		}
		return params_.setCurrent(params_.idForKey(to), value);
	}
	std::optional<int> optionIndex(std::string_view name, std::string_view option) const override
	{
		const ParameterSpec* spec = params_.spec(params_.idForKey(name));
		const int index = spec == nullptr ? -1 : spec->optionIndex(option);
		return index < 0 ? std::nullopt : std::optional<int>(index);
	}
	Error control(std::string_view name, Control& out) const override
	{
		HostFlags flags;
		if (Error e = params_.getFlags(params_.idForKey(name), flags)) {
			return e;
		}
		out = {flags.has(HostFlag::Hidden), !flags.has(HostFlag::Disabled)};
		return Error::none();
	}
	Error setControl(std::string_view name, const Control& control) override
	{
		const ParameterId id = params_.idForKey(name);
		const ParameterSpec* spec = params_.spec(id);
		HostFlags flags = spec == nullptr ? HostFlags() : spec->hostFlags;
		flags.set(HostFlag::Hidden, control.secret);
		flags.set(HostFlag::Disabled, !control.enabled);
		return params_.setFlags(id, flags);
	}

private:
	ParameterService& params_;
};

/*! Runs the rows the manifest's menu was declared with. */
class ManifestLicensing final : public Licensing {
public:
	ManifestLicensing(const EffectManifest& manifest, std::shared_ptr<LicensingProvider> provider, const ParameterSpec* menu)
	    : Licensing(manifest.licensing, {manifest.identity.uuid, manifest.identity.name, manifest.version}, std::move(provider))
	{
		if (menu != nullptr) {
			rows_ = menu->options;
		}
	}
};

StoredVersion currentVersion(Effect& effect)
{
	return {effect.manifest().schemaVersion, effect.services().identity().pluginVersion};
}

std::vector<SchemaRenames> renamesOf(const EffectManifest& manifest)
{
	std::vector<SchemaRenames> steps;
	for (const Migration& migration : manifest.migrations) {
		steps.push_back({migration.fromSchemaVersion, migration.renames});
	}
	return steps;
}

}  // namespace

Error captureScene(ParameterService& parameters, Time time, double frameRate, SceneSnapshot& out)
{
	return captureScene(ManifestParamAccess(parameters), time, frameRate, out);
}

std::unique_ptr<Versioning> manifestVersioning(Effect& effect)
{
	return std::make_unique<Versioning>(currentVersion(effect), renamesOf(effect.manifest()), [&effect](unsigned from, unsigned to, Version version) { return effect.onMigrate(from, to, version); });
}

std::unique_ptr<Visibility> manifestVisibility(Effect& effect)
{
	const ParameterService& params = effect.services().parameters();
	std::vector<VisibilityRule> rules;
	for (const ParameterId id : params.ids()) {
		if (const ParameterSpec* spec = params.spec(id); spec != nullptr) {
			rules.push_back({spec->key, spec->visibleWhen, spec->enabledWhen});
		}
	}
	return std::make_unique<Visibility>(rules);
}

std::unique_ptr<About> manifestAbout(Effect& effect)
{
	return std::make_unique<About>(effect.manifest().about);
}

std::unique_ptr<Debug> manifestDebug(Effect& effect)
{
	const ParameterService& params = effect.services().parameters();
	std::set<std::string> keepHidden;
	for (const ParameterId id : params.ids()) {
		if (const ParameterSpec* spec = params.spec(id); spec != nullptr && (spec->appFlags.has(AppFlag::NoDebug) || isReservedParameterId(id))) {
			keepHidden.insert(spec->key);
		}
	}
	return std::make_unique<Debug>(std::move(keepHidden), !effect.manifest().licensing.empty());
}

std::unique_ptr<Licensing> manifestLicensing(OfxHostServices& services)
{
	return std::make_unique<ManifestLicensing>(services.manifest(), services.licensingProvider(), services.parameters().spec(kParameterIdLicensingMenu));
}

std::unique_ptr<InstanceTracker> manifestInstanceTracker(Effect& effect)
{
	const EffectIdentity& identity = effect.manifest().identity;
	return std::make_unique<InstanceTracker>(identity.uuid.empty() ? identity.ofxId : identity.uuid);
}

// ---- ManifestEffect -----------------------------------------------------------------------------

void ManifestEffect::describe(EffectDescriptor&)
{
	throw OfxGripException(Error::make(ErrorCode::WrongPhase, "The manifest describes this effect"));
}

void ManifestEffect::describeInContext(ContextDescriptor&)
{
	throw OfxGripException(Error::make(ErrorCode::WrongPhase, "The manifest describes this effect"));
}

Error ManifestEffect::created()
{
	// The instance stays when the hook fails, and the host gets the status.
	effect_.setCreationError(effect_.onCreate());
	PlainEvent finished(EventId::FinishSetup);
	effect_.bus().post(finished);
	PlainEvent added(EventId::AddedToDocument);
	effect_.bus().post(added);
	return Error::none();
}

Error ManifestEffect::changed(const InstanceChangedArgs& change)
{
	const ChangeEvent event = changeEvent(effect_, EventId::InstanceChanged, change);
	if (Error e = effect_.onInstanceChanged(event)) {
		return e;
	}
	const ParameterSpec* spec = change.isClip ? nullptr : effect_.services().parameters().spec(event.parameter);
	if (spec == nullptr || (spec->type != ParameterType::PushButton && spec->type != ParameterType::Analyzer && spec->type != ParameterType::Help)) {
		return Error::none();
	}
	return clicked(*spec, change);
}

Error ManifestEffect::clicked(const ParameterSpec& spec, const InstanceChangedArgs& change)
{
	LogService& log = effect_.services().log();
	// A selector that names a registered action replaces the button's default action.
	const Effect::ClickAction* action = spec.selector.empty() ? nullptr : effect_.clickAction(spec.selector);
	if (action == nullptr && spec.type == ParameterType::Analyzer) {
		// An analyzer control starts the pass over the source clip, as FxGrip's does.
		const AnalysisResult result = effect_.runAnalysis(AnalysisRequest{});
		if (result.error) {
			log.warning("Analysis stopped: " + result.error.describe());
		}
	}
	if (const auto link = spec.meta.find("reroll"); action == nullptr && link != spec.meta.end() && link->second.is<std::string>()) {
		if (Error rolled = effect_.rerollRandom(link->second.as<std::string>(), change.time)) {
			log.warning("Reroll failed: " + rolled.describe());
		}
	}
	ChangeEvent event = changeEvent(effect_, EventId::ParameterClicked, change);
	if (Error e = effect_.bus().post(event)) {
		return e;
	}
	if (Error e = effect_.onParameterClicked(event.parameter)) {
		return e;
	}
	return action != nullptr ? (*action)(spec.id, change.time) : Error::none();
}

void ManifestEffect::buildSnapshot(RenderSnapshotBuilder& builder)
{
	effect_.fillSnapshot(builder);
}

std::optional<RectD> ManifestEffect::regionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot)
{
	RectD region;
	bool handled = false;
	throwIf(effect_.onRegionOfDefinition(args, snapshot, region, handled));
	return handled ? std::optional<RectD>(region) : std::nullopt;
}

std::optional<ClipRegions> ManifestEffect::regionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot)
{
	ClipRegions regions;
	bool handled = false;
	throwIf(effect_.onRegionsOfInterest(args, snapshot, regions, handled));
	return handled ? std::optional<ClipRegions>(std::move(regions)) : std::nullopt;
}

std::optional<ClipFrames> ManifestEffect::framesNeeded(Time time, const RenderSnapshot& snapshot)
{
	ClipFrames frames;
	bool handled = false;
	throwIf(effect_.onFramesNeeded(time, snapshot, frames, handled));
	return handled ? std::optional<ClipFrames>(std::move(frames)) : std::nullopt;
}

std::optional<Identical> ManifestEffect::identity(const IsIdentityArgs& args, const RenderSnapshot& snapshot)
{
	std::string clip;
	// A retimer that passes its source through shows the frame the host names.
	Time time = snapshot.info().sourceTime.value_or(args.time);
	bool identity = false;
	throwIf(effect_.onIsIdentity(args, snapshot, clip, time, identity));
	return identity ? std::optional<Identical>(Identical{std::move(clip), time}) : std::nullopt;
}

std::optional<ClipPreferences> ManifestEffect::clipPreferences()
{
	ClipPreferences preferences;
	bool handled = false;
	throwIf(effect_.onClipPreferences(preferences, handled));
	return handled ? std::optional<ClipPreferences>(std::move(preferences)) : std::nullopt;
}

Error ManifestEffect::sequenceBegan(const SequenceRenderArgs& args)
{
	return effect_.onBeginSequenceRender(args);
}

Error ManifestEffect::sequenceEnded(const SequenceRenderArgs& args)
{
	return effect_.onEndSequenceRender(args);
}

Error ManifestEffect::render(RenderFrame& frame)
{
	RenderContext context(frame, effect_.services());
	if (Error e = effect_.render(context)) {
		// The `Render` event follows a cancelled render too.
		return e.isCancellation() ? Error::none() : e;
	}
	const Licensing* licensing = effect_.licensing();
	const std::optional<WatermarkConfiguration> mark = licensing == nullptr ? std::nullopt : licensing->watermarkFor(frame.snapshot.license());
	if (mark && frame.args.openGLEnabled) {
		return Error::make(ErrorCode::Unsupported, "An OpenGL render has no output image to mark");
	}
	return mark ? applyRenderWatermark(context, *mark) : Error::none();
}

std::unique_ptr<ImageEffect> attachNativeEffect(Effect& effect, std::vector<ManifestFeature> features)
{
	OfxHostServices& services = effect.ofxServices();
	const Capabilities& capabilities = services.manifest().capabilities;
	InstanceActions::Attachment attachment;
	attachment.context = services.context();
	for (const ClipSpec& clip : services.inputClips()) {
		ClipDeclaration& declaration = attachment.clips.emplace_back();
		declaration.name = clip.name;
		declaration.label = clip.label;
		declaration.components = clip.components;
		declaration.optional = clip.optional;
		declaration.mask = clip.isMask;
		declaration.temporalAccess = clip.temporalAccess;
	}
	attachment.components.push_back(std::make_unique<EventBusComponent>(effect, std::move(features)));
	attachment.params = std::make_unique<ManifestParamAccess>(services.parameters());
	attachment.bundlePath = services.identity().bundlePath.string();
	attachment.colourManagement = capabilities.colorManagement;
	attachment.temporalAccess = capabilities.temporalClipAccess;
	attachment.depths = capabilities.depths;
	auto native = std::make_unique<ManifestEffect>(effect);
	InstanceActions::attach(*native, services.host(), std::move(attachment));
	return native;
}

OFXGRIP_NAMESPACE_END
