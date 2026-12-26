// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "ManifestEffect.hpp"

#include "effect/InstanceActions.hpp"

#include <ofxgrip/ofx/Effect.hpp>
#include <ofxgrip/ofx/RenderWatermark.hpp>

#include <algorithm>
#include <map>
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

Error EventBusComponent::post(EventId id)
{
	PlainEvent event(id);
	return effect_.bus().post(event);
}

void EventBusComponent::openCreation()
{
	effect_.loadExtensions(effect_.extensions());
	effect_.bus().post(creation_, false, {.last = Versioning::kPriority - 1});
}

Error EventBusComponent::created(ImageEffect&)
{
	if (!creation_.vetoed()) {
		effect_.bus().post(creation_, false, {.first = Versioning::kPriority});
	}
	return Error::none();
}

void EventBusComponent::destroyed(ImageEffect&) noexcept
{
	try {
		PlainEvent event(EventId::DestroyInstance);
		effect_.bus().post(event, true);
		effect_.extensions().unloadAll();
	} catch (const std::exception& e) {
		effect_.services().log().error(std::string("An observer of the instance's end threw: ") + e.what());
	} catch (...) {
		effect_.services().log().error("An observer of the instance's end threw an unknown exception");
	}
}

Error EventBusComponent::changesBegan(ImageEffect&)
{
	return post(EventId::BeginInstanceChanged);
}

Error EventBusComponent::changed(ImageEffect&, const InstanceChangedArgs& change)
{
	ChangeEvent event = changeEvent(effect_, EventId::InstanceChanged, change);
	return effect_.bus().post(event);
}

Error EventBusComponent::changesEnded(ImageEffect&)
{
	return post(EventId::EndInstanceChanged);
}

Error EventBusComponent::flush(ImageEffect&)
{
	return post(EventId::Flush);
}

Error EventBusComponent::syncPrivateData(ImageEffect&)
{
	post(EventId::SyncPrivateData);
	return Error::none();
}

void EventBusComponent::purgeCaches(ImageEffect&)
{
	throwIf(post(EventId::PurgeCaches));
}

void EventBusComponent::buildSnapshot(ImageEffect&, RenderSnapshotBuilder& builder)
{
	SnapshotEvent event(builder);
	effect_.bus().post(event);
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

Error EventBusOpening::created(ImageEffect&)
{
	bus_.openCreation();
	return Error::none();
}

// ---- ManifestVersioning -------------------------------------------------------------------------

namespace {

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

ManifestVersioning::ManifestVersioning(Effect& effect)
    : Versioning(currentVersion(effect), renamesOf(effect.manifest()), [&effect](unsigned from, unsigned to, Version version) { return effect.onMigrate(from, to, version); }), effect_(effect)
{
}

bool ManifestVersioning::hasParameter(ImageEffect&, const std::string& name) const
{
	return effect_.services().parameters().idForKey(name) != kParameterIdNone;
}

Error ManifestVersioning::rename(ImageEffect&, const std::string& from, const std::string& to)
{
	ParameterService& params = effect_.services().parameters();
	Value value;
	if (Error e = params.getCurrent(params.idForKey(from), value)) {
		return e;
	}
	return params.setCurrent(params.idForKey(to), value);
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
	LicensingExtension* licensing = effect_.licensingExtension();
	const std::optional<WatermarkConfiguration> mark = licensing == nullptr ? std::nullopt : licensing->watermarkFor(frame.snapshot.license());
	if (mark && frame.args.openGLEnabled) {
		return Error::make(ErrorCode::Unsupported, "An OpenGL render has no output image to mark");
	}
	return mark ? applyRenderWatermark(context, *mark) : Error::none();
}

std::unique_ptr<ImageEffect> attachNativeEffect(Effect& effect, std::vector<std::unique_ptr<Component>> features)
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
	auto bus = std::make_unique<EventBusComponent>(effect);
	attachment.components = std::move(features);
	attachment.components.push_back(std::make_unique<EventBusOpening>(*bus));
	attachment.components.push_back(std::move(bus));
	std::stable_sort(attachment.components.begin(), attachment.components.end(), [](const auto& a, const auto& b) { return a->priority() < b->priority(); });
	attachment.bundlePath = services.identity().bundlePath.string();
	attachment.colourManagement = capabilities.colorManagement;
	attachment.temporalAccess = capabilities.temporalClipAccess;
	attachment.depths = capabilities.depths;
	auto native = std::make_unique<ManifestEffect>(effect);
	InstanceActions::attach(*native, services.host(), std::move(attachment));
	return native;
}

OFXGRIP_NAMESPACE_END
