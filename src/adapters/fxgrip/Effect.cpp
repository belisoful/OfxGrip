// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/Effect.hpp>

#include <ofxgrip/core/CustomInterpolation.hpp>
#include <ofxgrip/core/LicensingProviders.hpp>
#include <ofxgrip/adapters/fxgrip/Descriptor.hpp>
#include <ofxgrip/adapters/fxgrip/WindowExtension.hpp>
#include <ofxgrip/ofx/effect/RenderWatermark.hpp>

#include "EventBusComponent.hpp"
#include "ManifestFeatures.hpp"
#include "ManifestPlugin.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <random>
#include <utility>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

void throwIf(const Error& e)
{
	if (e) {
		throw OfxGripException(e);
	}
}

}  // namespace

Effect::Effect() : bus_(std::make_unique<EventBus>()), extensions_(std::make_unique<ExtensionSystem>(*this)) {}

Effect::~Effect()
{
	extensions_->unloadAll();
	metaExtension_ = nullptr;
	presetsExtension_ = nullptr;
	regressionExtension_ = nullptr;
	channelRelay_ = nullptr;
}

HostServices& Effect::services()
{
	if (!services_) {
		throw OfxGripException(Error::make(ErrorCode::BadHandle, "The effect is not attached to a host"));
	}
	return *services_;
}

const EffectManifest& Effect::manifest() const
{
	return plugin_ ? plugin_->manifest() : emptyManifest_;
}

void Effect::loadExtensions(ExtensionSystem&) {}
Error Effect::onCreate()
{
	return Error::none();
}
Error Effect::onMigrate(unsigned, unsigned, Version)
{
	return Error::none();
}
Error Effect::onAnalyzeFrame(const ImageView&, Time, long, Bytes&, bool& store)
{
	store = false;
	return Error::none();
}
Error Effect::onInstanceChanged(const ChangeEvent&)
{
	return Error::none();
}
Error Effect::onParameterClicked(ParameterId)
{
	return Error::none();
}
Error Effect::rerollRandom(std::string_view key, Time time)
{
	for (const auto& [id, binding] : services_->bindings()) {
		const ParameterSpec& spec = binding.spec;
		if (spec.key != key || spec.type != ParameterType::Random) {
			continue;
		}
		const double low = spec.minimum.empty() ? 0.0 : spec.minimum[0];
		const double high = spec.maximum.empty() ? 2147483647.0 : spec.maximum[0];
		const auto lowest = static_cast<std::int64_t>(std::ceil(std::min(low, high)));
		const auto highest = static_cast<std::int64_t>(std::floor(std::max(low, high)));
		std::random_device seed;
		std::mt19937_64 engine(seed());
		std::uniform_int_distribution<std::int64_t> draw(lowest, std::max(lowest, highest));
		return services_->parameters().set(id, time, Value(static_cast<int>(draw(engine))));
	}
	return Error::make(ErrorCode::BadIndex, "No Random parameter has the key " + std::string(key));
}

Error Effect::setKeyframeValues(std::string_view key, const std::vector<double>& values, const std::vector<double>& fractions, std::string_view undoName)
{
	const auto invalid = [&](const char* reason) { return Error::make(ErrorCode::InvalidParameter, reason).with("parameter", std::string(key)); };
	ParameterService& params = services_->parameters();
	const ParameterId id = params.idForKey(key);
	const ParameterSpec* spec = params.spec(id);
	const bool integer = spec != nullptr && spec->type == ParameterType::Int;
	if (spec == nullptr || (!integer && spec->type != ParameterType::Float && spec->type != ParameterType::Percent && spec->type != ParameterType::Angle) || spec->hostFlags.has(HostFlag::NotAnimatable)) {
		return invalid("The parameter takes no keyframe values");
	}
	if (values.empty() || !std::all_of(values.begin(), values.end(), [](double value) { return std::isfinite(value); })) {
		return invalid("The keyframes need finite values");
	}
	std::vector<double> places = fractions;
	if (places.empty()) {
		for (std::size_t i = 0; i < values.size(); ++i) {
			places.push_back(values.size() > 1 ? static_cast<double>(i) / static_cast<double>(values.size() - 1) : 0.0);
		}
	}
	double previous = -1;
	const bool fits = places.size() == values.size() && std::all_of(places.begin(), places.end(), [&](double place) { return place >= 0 && place <= 1 && place > std::exchange(previous, place); });
	if (!fits) {
		return invalid("The keyframe fractions must increase from 0 through 1, one for each value");
	}
	const auto [first, last] = services_->time().timeBounds();
	if (!std::isfinite(first) || !std::isfinite(last) || last < first || (last == first && values.size() > 1)) {
		return invalid("The effect reports no duration to place keyframes in");
	}
	std::optional<EditScope> scope;
	if (!undoName.empty()) {
		scope.emplace(*services_, undoName);
	}
	// Checked first, so a refusal does not cost the old keyframes.
	if (!params.canWrite()) {
		return Error::make(ErrorCode::WrongPhase, "Parameter writes are not allowed in this phase");
	}
	if (Error e = removeKeyframes(key)) {
		return e;
	}
	for (std::size_t i = 0; i < values.size(); ++i) {
		const Value value = integer ? Value(static_cast<int>(std::lround(std::clamp(values[i], -2147483648.0, 2147483647.0)))) : Value(values[i]);
		if (Error e = params.set(id, first + (last - first) * places[i], value)) {
			return e;
		}
	}
	return Error::none();
}

Error Effect::removeKeyframes(std::string_view key)
{
	ParameterService& params = services_->parameters();
	const ParameterId id = params.idForKey(key);
	if (id == kParameterIdNone) {
		return Error::make(ErrorCode::NotFound, "No such parameter").with("parameter", std::string(key));
	}
	int count = 0;
	if (Error e = params.keyframeCount(id, count)) {
		return e;
	}
	return count > 0 ? params.deleteAllKeyframes(id) : Error::none();
}

void Effect::setClickAction(std::string name, ClickAction action)
{
	if (action) {
		clickActions_.insert_or_assign(std::move(name), std::move(action));
	} else {
		clickActions_.erase(name);
	}
}
void Effect::setChangeAction(std::string name, ChangeAction action)
{
	if (action) {
		changeActions_.insert_or_assign(std::move(name), std::move(action));
	} else {
		changeActions_.erase(name);
	}
}

const Effect::ClickAction* Effect::clickAction(std::string_view name) const
{
	const auto found = clickActions_.find(name);
	return found != clickActions_.end() ? &found->second : nullptr;
}

Error Effect::onBuildSnapshot(RenderSnapshotBuilder&, const RenderInfo&)
{
	return Error::none();
}
Error Effect::onRegionOfDefinition(const RegionArgs&, const RenderSnapshot&, RectD&, bool& handled)
{
	handled = false;
	return Error::none();
}
Error Effect::onRegionsOfInterest(const RegionArgs&, const RenderSnapshot&, std::map<std::string, RectD>&, bool& handled)
{
	handled = false;
	return Error::none();
}
Error Effect::onFramesNeeded(Time, const RenderSnapshot&, std::map<std::string, std::vector<FrameRange>>&, bool& handled)
{
	handled = false;
	return Error::none();
}
Error Effect::onIsIdentity(const IsIdentityArgs&, const RenderSnapshot&, std::string&, Time&, bool& identity)
{
	identity = false;
	return Error::none();
}
Error Effect::onClipPreferences(ClipPreferences&, bool& handled)
{
	handled = false;
	return Error::none();
}
Error Effect::onBeginSequenceRender(const SequenceRenderArgs&)
{
	return Error::none();
}
Error Effect::onEndSequenceRender(const SequenceRenderArgs&)
{
	return Error::none();
}
std::string Effect::interpolateCustom(const ParameterSpec&, std::string_view left, std::string_view right, double amount, Time) const
{
	return interpolateCustomText(left, right, amount);
}

std::string Effect::interpolateCustom(const ParamDeclaration& param, const std::string& left, const std::string& right, double amount, Time time)
{
	const ParameterBinding* known = services_ ? services_->binding(param.id) : nullptr;
	return known == nullptr ? interpolateCustomText(left, right, amount) : interpolateCustom(known->spec, left, right, amount, time);
}

Effect* Effect::from(ImageEffect& instance) noexcept
{
	return dynamic_cast<Effect*>(&instance);
}

void Effect::describe(EffectDescriptor& effect)
{
	plugin_->describe(effect);
}

void Effect::describeInContext(ContextDescriptor& context)
{
	plugin_->describeInContext(context);
	prepareContext(context);
	context.add<EventBusComponent>(*this);
}

std::vector<ManifestFeature> Effect::attach()
{
	services_ = std::make_unique<OfxHostServices>(*this, plugin_->manifest(), plugin_->newIdentity(bundlePath()), *bus_, plugin_->parameters());
	services_->setLicensingProvider(plugin_->factory().licensingProvider());
	services_->repairFontMenus();
	parameters_ = std::make_unique<ParameterModel>(services_->parameters());
	std::vector<ManifestFeature> features = makeFeatures();
	loadFrameworkExtensions();
	return features;
}

namespace {

/*! Whether the manifest asks for the analysis records. */
bool analyzes(OfxHostServices& services)
{
	const ParameterService& params = services.parameters();
	const std::vector<ParameterId> ids = params.ids();
	return services.manifest().property("analysis", false) || std::any_of(ids.begin(), ids.end(), [&](ParameterId id) {
		const ParameterSpec* spec = params.spec(id);
		return spec != nullptr && (spec->type == ParameterType::Analyzer || spec->type == ParameterType::ObjectTracker);
	});
}

}  // namespace

std::vector<ManifestFeature> Effect::makeFeatures()
{
	std::vector<ManifestFeature> features;
	const auto add = [&features](auto feature, std::map<EventId, int> places) {
		auto* made = feature.get();
		features.push_back({std::move(feature), std::move(places)});
		return made;
	};
	if (services_->manifest().property("trackInstances", false)) {
		instanceTracker_ = add(manifestInstanceTracker(*this), {{EventId::CreateInstance, InstanceTracker::kPriority}, {EventId::DestroyInstance, kPriorityDefault}});
	}
	versioning_ = add(manifestVersioning(*this), {{EventId::CreateInstance, Versioning::kPriority}});
	if (manages("manageVisibility")) {
		// A target preset at -10 may change what a rule reads.
		visibility_ = add(manifestVisibility(*this), {{EventId::CreateInstance, Visibility::kPriority}, {EventId::InstanceChanged, 0}, {EventId::SyncPrivateData, 0}, {EventId::DestroyInstance, 0}});
	}
	if (analyzes(*services_)) {
		analysis_ = add(std::make_unique<Analysis>(), {{EventId::CreateInstance, Analysis::kPriority}, {EventId::Flush, kPriorityFrameworkFlush}});
	}
	if (services_->manifest().property("physicsBake", false)) {
		physicsBake_ = add(std::make_unique<PhysicsBake>(), {{EventId::CreateInstance, PhysicsBake::kPriority}, {EventId::SyncPrivateData, kPriorityFrameworkFlush}, {EventId::Flush, kPriorityFrameworkFlush}});
	}
	if (services_->manifest().property("scene", false)) {
		// The manifest declares the parameters and their rules.
		add(std::make_unique<SceneCapture>(0), {{EventId::BuildSnapshot, kPriorityDefault}});
	}
	if (!services_->manifest().licensing.empty() && services_->binding(kParameterIdLicenseStatus) != nullptr) {
		licensing_ = add(manifestLicensing(*services_), {{EventId::CreateInstance, Licensing::kPriority}, {EventId::InstanceChanged, Debug::kPriority - 1}, {EventId::BuildSnapshot, kPriorityDefault}, {EventId::Flush, kPriorityFrameworkFlush}, {EventId::DestroyInstance, kPriorityDefault}});
	}
	const auto menu = [](int priority) { return std::map<EventId, int>{{EventId::CreateInstance, priority}, {EventId::InstanceChanged, priority}, {EventId::DestroyInstance, priority}}; };
	if (!services_->manifest().about.empty() && services_->binding(kParameterIdAboutMenu) != nullptr) {
		about_ = add(manifestAbout(*this), menu(About::kPriority));
	}
	if (services_->binding(kParameterIdDebugMenu) != nullptr) {
		debug_ = add(manifestDebug(*this), menu(Debug::kPriority));
	}
	if (std::unique_ptr<Localization> localization = manifestLocalization(*this)) {
		// The event bus carries its traffic, so no action has a place for it.
		localization_ = add(std::move(localization), {});
	}
	return features;
}

bool Effect::manages(const char* property) const
{
	const std::map<std::string, Value>& properties = services_->manifest().properties;
	const auto found = properties.find(property);
	return found == properties.end() || found->second.toBool(true);
}

void Effect::loadFrameworkExtensions()
{
	const EffectManifest& m = services_->manifest();
	if (manages("manageMeta")) {
		metaExtension_ = static_cast<MetaExtension*>(extensions_->load(std::make_unique<MetaExtension>()));
		if (metaExtension_ != nullptr) {
			parameters_->setMetaManager(&metaExtension_->manager());
		}
	}
	MetaManager* metaManager = metaExtension_ == nullptr ? nullptr : &metaExtension_->manager();
	presets_ = std::make_unique<PresetManager>(*this, metaManager);
	bool hasPresetsControl = false;
	for (ParameterId id : services_->parameters().ids()) {
		const ParameterSpec* spec = services_->parameters().spec(id);
		hasPresetsControl = hasPresetsControl || (spec != nullptr && spec->type == ParameterType::Presets);
	}
	if (hasPresetsControl) {
		presetsExtension_ = static_cast<PresetsExtension*>(extensions_->load(std::make_unique<PresetsExtension>(metaManager)));
		presetsExtension_->windowProvider = [this]() -> InstanceWindow* { return extensions_->find<WindowExtension>(); };
		presetsExtension_->localize = [this](std::string_view text) { return stringTable() != nullptr ? stringTable()->localize(text) : std::string(text); };
	}
	if (localization_ != nullptr) {
		extensions_->load(localizedTraffic(*localization_));
	}
	if (m.property("channel", false)) {
		channelRelay_ = static_cast<ChannelRelayExtension*>(
		    extensions_->load(std::make_unique<ChannelRelayExtension>(std::make_shared<ChannelMailbox>(services_->paths().channelDirectory()), ChannelSettings::fromManifest(m), metaManager)));
	}
	if (const auto declared = m.properties.find(std::string(kTelemetryProperty)); declared != m.properties.end() && declared->second.is<std::string>()) {
		const std::string& measurementId = declared->second.as<std::string>();
		if (!measurementId.empty() && measurementId.front() != '-') {
			telemetry_ = static_cast<TelemetryExtension*>(extensions_->load(std::make_unique<TelemetryExtension>(measurementId)));
		}
	}
	if (m.property("regression", false)) {
		regressionExtension_ = static_cast<RegressionExtension*>(extensions_->load(std::make_unique<RegressionExtension>()));
	}
}

std::shared_ptr<LicensingProvider> EffectFactory::licensingProvider()
{
	std::lock_guard<std::mutex> lock(licensingMutex_);
	if (!licensingProviderCreated_) {
		licensingProviderCreated_ = true;
		const LicensingSpec& spec = manifest().licensing;
		if (!spec.empty()) {
			licensingProvider_ = createLicensingProvider(spec);
		}
	}
	return licensingProvider_;
}

FrameData* Effect::analysis()
{
	return analysis_ == nullptr ? nullptr : &analysis_->data();
}

AnalysisResult Effect::runAnalysis(const AnalysisRequest& request)
{
	// FxGrip holds every Tracking Opacity parameter at 0% for the pass, so a layer linked to one
	// adds nothing to an analyzed frame.
	std::vector<std::pair<ParameterId, Value>> held;
	if (services_ != nullptr) {
		ParameterService& params = services_->parameters();
		for (const auto& [id, binding] : services_->bindings()) {
			Value previous;
			if (binding.spec.type == ParameterType::TrackingOpacity && params.getCurrent(id, previous).ok() && params.setCurrent(id, Value(0.0)).ok()) {
				held.emplace_back(id, std::move(previous));
			}
		}
	}
	AnalysisResult result = fxgrip::runAnalysis(*this, request);
	for (const auto& [id, previous] : held) {
		if (Error e = services_->parameters().setCurrent(id, previous)) {
			services_->log().warning("Tracking Opacity was not restored: " + e.describe());
		}
	}
	return result;
}

std::optional<Bytes> Effect::analysisRecordAt(Time time) const
{
	return analysis_ == nullptr ? std::nullopt : analysis_->recordAt(time);
}

const StringTable* Effect::stringTable() const
{
	return localization_ == nullptr ? nullptr : &localization_->table();
}

PresetManager& Effect::presets()
{
	if (!presets_) {
		throw OfxGripException(Error::make(ErrorCode::BadHandle, "The effect is not attached to a host"));
	}
	return *presets_;
}

ParameterModel& Effect::parameters()
{
	if (!parameters_) {
		throw OfxGripException(Error::make(ErrorCode::BadHandle, "The effect is not attached to a host"));
	}
	return *parameters_;
}

Parameter* Effect::param(ParameterId id)
{
	return parameters_ ? parameters_->find(id) : nullptr;
}

Parameter* Effect::param(std::string_view key)
{
	return parameters_ ? parameters_->find(key) : nullptr;
}

MetaManager* Effect::meta()
{
	return metaExtension_ == nullptr ? nullptr : &metaExtension_->manager();
}

Error Effect::created()
{
	// The instance stays when the hook fails, and the host gets the status.
	creationError_ = onCreate();
	PlainEvent finished(EventId::FinishSetup);
	bus_->post(finished);
	PlainEvent added(EventId::AddedToDocument);
	bus_->post(added);
	return Error::none();
}

Error Effect::changed(const InstanceChangedArgs& change)
{
	const ChangeEvent event = manifestChange(*this, EventId::InstanceChanged, change);
	if (Error e = onInstanceChanged(event)) {
		return e;
	}
	const ParameterSpec* spec = change.isClip ? nullptr : services_->parameters().spec(event.parameter);
	if (spec == nullptr) {
		return Error::none();
	}
	if (spec->type == ParameterType::PushButton || spec->type == ParameterType::Analyzer || spec->type == ParameterType::Help) {
		return clicked(*spec, change);
	}
	const auto action = changeActions_.find(spec->selector);
	if (action == changeActions_.end() || change.reason == ChangeReason::TimeChanged) {
		return Error::none();
	}
	// The action can replace its own entry.
	const ChangeAction run = action->second;
	return run(spec->id, change.time);
}

Error Effect::clicked(const ParameterSpec& spec, const InstanceChangedArgs& change)
{
	LogService& log = services_->log();
	// A selector that names a registered action replaces the button's default action.
	const Effect::ClickAction* action = spec.selector.empty() ? nullptr : clickAction(spec.selector);
	if (action == nullptr && spec.type == ParameterType::Analyzer) {
		// An analyzer control starts the pass over the source clip, as FxGrip's does.
		const AnalysisResult result = runAnalysis(AnalysisRequest{});
		if (result.error) {
			log.warning("Analysis stopped: " + result.error.describe());
		}
	}
	if (const auto link = spec.meta.find("reroll"); action == nullptr && link != spec.meta.end() && link->second.is<std::string>()) {
		if (Error rolled = rerollRandom(link->second.as<std::string>(), change.time)) {
			log.warning("Reroll failed: " + rolled.describe());
		}
	}
	ChangeEvent event = manifestChange(*this, EventId::ParameterClicked, change);
	if (Error e = bus_->post(event)) {
		return e;
	}
	if (Error e = onParameterClicked(event.parameter)) {
		return e;
	}
	return action != nullptr ? (*action)(spec.id, change.time) : Error::none();
}

void Effect::readParameters(RenderSnapshotBuilder& builder, Time time)
{
	RenderInfo full = builder.info();
	full.resolvePage = services_->resolvePage();
	ParameterService& params = services_->parameters();
	if (services_->binding(kParameterIdColorSpace) != nullptr) {
		// A choice other than Automatic names the colourspace itself (Q-RESOLVE-028).
		Value choice;
		if (params.get(kParameterIdColorSpace, time, choice).ok()) {
			const std::string_view chosen = colorSpaceOfMenuEntry(choice.toInt(0));
			if (!chosen.empty()) {
				full.colourspace = std::string(chosen);
			}
		}
	}
	builder.setInfo(full);
	for (const auto& [id, binding] : services_->bindings()) {
		if (!binding.spec.hasState()) {
			continue;
		}
		Value value;
		if (!params.get(id, time, value).ok()) {
			continue;
		}
		const ParameterSpec& spec = binding.spec;
		if (const RGB* color = value.tryAs<RGB>(); color != nullptr && (spec.alphaParameter != kParameterIdNone || spec.alpha != 1.0)) {
			double alpha = spec.alpha;
			Value source;
			if (spec.alphaParameter != kParameterIdNone && params.get(spec.alphaParameter, time, source).ok()) {
				alpha = source.toDouble(alpha);
			}
			value = RGBA{color->r, color->g, color->b, alpha};
		}
		builder.set(id, std::move(value));
	}
	builder.setLicense(LicenseState::Unknown);
}

void Effect::buildSnapshot(RenderSnapshotBuilder& builder)
{
	const RenderInfo info = builder.info();
	(void)onBuildSnapshot(builder, info);
}

std::optional<RectD> Effect::regionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot)
{
	RectD region;
	bool handled = false;
	throwIf(onRegionOfDefinition(args, snapshot, region, handled));
	return handled ? std::optional<RectD>(region) : std::nullopt;
}

std::optional<ClipRegions> Effect::regionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot)
{
	ClipRegions regions;
	bool handled = false;
	throwIf(onRegionsOfInterest(args, snapshot, regions, handled));
	return handled ? std::optional<ClipRegions>(std::move(regions)) : std::nullopt;
}

std::optional<ClipFrames> Effect::framesNeeded(Time time, const RenderSnapshot& snapshot)
{
	ClipFrames frames;
	bool handled = false;
	throwIf(onFramesNeeded(time, snapshot, frames, handled));
	return handled ? std::optional<ClipFrames>(std::move(frames)) : std::nullopt;
}

std::optional<Identical> Effect::identity(const IsIdentityArgs& args, const RenderSnapshot& snapshot)
{
	std::string clip;
	// A retimer that passes its source through shows the frame the host names.
	Time time = snapshot.info().sourceTime.value_or(args.time);
	bool identity = false;
	throwIf(onIsIdentity(args, snapshot, clip, time, identity));
	return identity ? std::optional<Identical>(Identical{std::move(clip), time}) : std::nullopt;
}

std::optional<ClipPreferences> Effect::clipPreferences()
{
	ClipPreferences preferences;
	bool handled = false;
	throwIf(onClipPreferences(preferences, handled));
	return handled ? std::optional<ClipPreferences>(std::move(preferences)) : std::nullopt;
}

Error Effect::sequenceBegan(const SequenceRenderArgs& args)
{
	return onBeginSequenceRender(args);
}

Error Effect::sequenceEnded(const SequenceRenderArgs& args)
{
	return onEndSequenceRender(args);
}

Error Effect::render(RenderFrame& frame)
{
	RenderContext context(frame, *services_);
	if (Error e = render(context)) {
		// The `Render` event follows a cancelled render too.
		return e.isCancellation() ? Error::none() : e;
	}
	const Licensing* licensing = licensing_;
	const std::optional<WatermarkConfiguration> mark = licensing == nullptr ? std::nullopt : licensing->watermarkFor(frame.snapshot.license());
	if (mark && frame.args.openGLEnabled) {
		return Error::make(ErrorCode::Unsupported, "An OpenGL render has no output image to mark");
	}
	return mark ? applyRenderWatermark(context, *mark) : Error::none();
}

OFXGRIP_FXGRIP_NAMESPACE_END
