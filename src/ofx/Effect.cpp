// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/Effect.hpp>

#include <ofxgrip/core/CustomInterpolation.hpp>
#include <ofxgrip/core/LicensingProviders.hpp>
#include <ofxgrip/ofx/Descriptor.hpp>

#include "ManifestEffect.hpp"
#include "effect/InstanceActions.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>

OFXGRIP_NAMESPACE_BEGIN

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
	return services_ ? services_->manifest() : emptyManifest_;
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
void Effect::setClickAction(std::string name, ClickAction action)
{
	if (action) {
		clickActions_.insert_or_assign(std::move(name), std::move(action));
	} else {
		clickActions_.erase(name);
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
std::unique_ptr<OverlayControl> Effect::createOverlay(OverlayParameters&)
{
	return nullptr;
}

std::string Effect::interpolateCustom(const ParameterSpec&, std::string_view left, std::string_view right, double amount, Time) const
{
	return interpolateCustomText(left, right, amount);
}

Effect* Effect::from(ImageEffect& instance) noexcept
{
	const auto* native = dynamic_cast<ManifestEffect*>(&instance);
	return native == nullptr ? nullptr : &native->effect();
}

void Effect::attach(std::unique_ptr<OfxHostServices> services, const CreateInstanceArgs& args)
{
	services_ = std::move(services);
	services_->setResolvePage(args.resolvePage);
	parameters_ = std::make_unique<ParameterModel>(services_->parameters());
	native_ = attachNativeEffect(*this, makeFeatures());
	loadFrameworkExtensions();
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
	if (!m.licensing.empty() && services_->binding(kParameterIdLicenseStatus) != nullptr) {
		std::shared_ptr<LicensingProvider> provider = services_->licensingProvider();
		if (!provider) {
			provider = LicensingProviders::create(m.licensing.provider, m.licensing.settings);
		}
		if (!provider) {
			services_->log().warning("No licensing provider is registered under " + m.licensing.provider);
		}
		if (auto* trial = dynamic_cast<TrialLicensingProvider*>(provider.get()); trial != nullptr && trial->directory().empty()) {
			trial->setDirectory(services_->paths().userSupportDirectory());
		}
		if (auto* file = dynamic_cast<FileLicensingProvider*>(provider.get()); file != nullptr && file->directory().empty()) {
			file->setDirectory(services_->paths().userSupportDirectory());
		}
		const ParameterId debugMenu = services_->binding(kParameterIdDebugMenu) != nullptr ? kParameterIdDebugMenu : kParameterIdNone;
		licensingExtension_ = static_cast<LicensingExtension*>(extensions_->load(std::make_unique<LicensingExtension>(provider, m.licensing, kParameterIdLicenseStatus, kParameterIdLicensingMenu, debugMenu)));
	}
}

std::shared_ptr<LicensingProvider> EffectFactory::licensingProvider()
{
	std::lock_guard<std::mutex> lock(licensingMutex_);
	if (!licensingProviderCreated_) {
		licensingProviderCreated_ = true;
		const LicensingSpec& spec = manifest().licensing;
		if (!spec.empty()) {
			licensingProvider_ = LicensingProviders::create(spec.provider, spec.settings);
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
	AnalysisResult result = ofxgrip::runAnalysis(*this, request);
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

RenderSnapshot Effect::buildSnapshot(const RenderInfo& info)
{
	RenderSnapshotBuilder builder;
	builder.setInfo(info);
	fillSnapshot(builder);
	InstanceActions::addToSnapshot(nativeEffect(), builder);
	return builder.build();
}

void Effect::fillSnapshot(RenderSnapshotBuilder& builder)
{
	RenderInfo full = builder.info();
	const Time time = full.time;
	full.resolvePage = services_->resolvePage();
	ParameterService& params = services_->parameters();
	if (services_->binding(kParameterIdColorSpace) != nullptr) {
		// A choice other than Automatic names the colourspace itself (Q-RESOLVE-028).
		Value choice;
		if (params.get(kParameterIdColorSpace, time, choice).ok()) {
			const std::span<const ColorSpaceChoice> choices = colorSpaceChoices();
			const int index = choice.toInt(0);
			if (index >= 1 && static_cast<std::size_t>(index) <= choices.size()) {
				full.colourspace = std::string(choices[static_cast<std::size_t>(index) - 1].ofxName);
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
	onBuildSnapshot(builder, full);
}

Error Effect::flush()
{
	return InstanceActions::flush(*native_);
}

OFXGRIP_NAMESPACE_END
