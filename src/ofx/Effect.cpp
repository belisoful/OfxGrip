// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/Effect.hpp>

#include <ofxgrip/core/CustomInterpolation.hpp>
#include <ofxgrip/core/LicensingProviders.hpp>
#include <ofxgrip/ofx/Descriptor.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>

OFXGRIP_NAMESPACE_BEGIN

const InputImage* RenderContext::input(std::string_view clip) const noexcept
{
	for (const InputImage& image : inputs) {
		if (image.clip == clip) {
			return &image;
		}
	}
	return nullptr;
}

const InputImage* RenderContext::inputAt(std::string_view clip, Time time)
{
	const InputImage* rendered = input(clip);
	if (rendered == nullptr ? time == args.time : rendered->time == time) {
		return rendered;
	}
	std::lock_guard<std::mutex> lock(fetchMutex_);
	for (const InputImage& image : fetched_) {
		if (image.clip == clip && image.time == time) {
			return image.connected ? &image : nullptr;
		}
	}
	InputImage image;
	image.clip = std::string(clip);
	image.time = time;
	if (fetcher_) {
		image.connected = fetcher_(clip, time, image);
	}
	fetched_.push_back(std::move(image));
	return fetched_.back().connected ? &fetched_.back() : nullptr;
}

Error RenderContext::forEachBand(const std::function<void(const RectI& band)>& work, unsigned bandCount)
{
	ThreadingService& threading = services.threading();
	if (bandCount == 0) {
		bandCount = std::max(1u, threading.cpuCount() * 2);
	}
	const RectI window = args.renderWindow.empty() ? output.desc.bounds : args.renderWindow.intersect(output.desc.bounds);
	return processBands(
	    window, bandCount,
	    [&threading](unsigned count, const std::function<void(unsigned)>& fn) { threading.parallelFor(count, [&fn](unsigned index, unsigned) { fn(index); }); },
	    [this]() { return abortRequested(); }, work);
}

Effect::Effect() : bus_(std::make_unique<EventBus>()), extensions_(std::make_unique<ExtensionSystem>(*this)) {}

Effect::~Effect()
{
	extensions_->unloadAll();
	metaExtension_ = nullptr;
	visibilityExtension_ = nullptr;
	versioningExtension_ = nullptr;
	presetsExtension_ = nullptr;
	aboutExtension_ = nullptr;
	debugExtension_ = nullptr;
	analysisExtension_ = nullptr;
	physicsBakeExtension_ = nullptr;
	i18nExtension_ = nullptr;
	instanceTracker_ = nullptr;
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

void Effect::attach(std::unique_ptr<OfxHostServices> services, const CreateInstanceArgs& args)
{
	services_ = std::move(services);
	services_->setResolvePage(args.resolvePage);
	parameters_ = std::make_unique<ParameterModel>(services_->parameters());
	loadFrameworkExtensions();
}

void Effect::loadFrameworkExtensions()
{
	const EffectManifest& m = services_->manifest();
	auto enabled = [&m](const char* property) {
		auto it = m.properties.find(property);
		return it == m.properties.end() || it->second.toBool(true);
	};
	versioningExtension_ = static_cast<VersioningExtension*>(
	    extensions_->load(std::make_unique<VersioningExtension>([this](unsigned from, unsigned to, Version fromVersion) { return onMigrate(from, to, fromVersion); })));
	if (enabled("manageMeta")) {
		metaExtension_ = static_cast<MetaExtension*>(extensions_->load(std::make_unique<MetaExtension>()));
		if (metaExtension_ != nullptr) {
			parameters_->setMetaManager(&metaExtension_->manager());
		}
	}
	if (enabled("manageVisibility")) {
		visibilityExtension_ = static_cast<VisibilityExtension*>(extensions_->load(std::make_unique<VisibilityExtension>()));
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
	if (!m.about.empty() && services_->binding(kParameterIdAboutMenu) != nullptr) {
		aboutExtension_ = static_cast<AboutExtension*>(extensions_->load(std::make_unique<AboutExtension>(m.about, kParameterIdAboutMenu)));
	}
	if (services_->binding(kParameterIdDebugMenu) != nullptr) {
		debugExtension_ = static_cast<DebugExtension*>(extensions_->load(std::make_unique<DebugExtension>(kParameterIdDebugMenu)));
	}
	bool hasAnalyzer = m.property("analysis", false);
	for (ParameterId id : services_->parameters().ids()) {
		const ParameterSpec* spec = services_->parameters().spec(id);
		hasAnalyzer = hasAnalyzer || (spec != nullptr && (spec->type == ParameterType::Analyzer || spec->type == ParameterType::ObjectTracker));
	}
	if (hasAnalyzer) {
		analysisExtension_ = static_cast<AnalysisExtension*>(extensions_->load(std::make_unique<AnalysisExtension>()));
	}
	if (m.property("physicsBake", false)) {
		physicsBakeExtension_ = static_cast<PhysicsBakeExtension*>(extensions_->load(std::make_unique<PhysicsBakeExtension>()));
	}
	if (m.property("scene", false)) {
		extensions_->load(std::make_unique<SceneExtension>());
	}
	if (m.property("internationalize", false)) {
		if (std::optional<StringTable> table = findStringTable(services_->identity().bundlePath, preferredLanguages())) {
			I18nExtension::Switches switches;
			switches.delocalizeNames = m.property("delocalizeNames", true);
			switches.delocalizeValues = m.property("delocalizeValues", switches.delocalizeNames);
			switches.delocalizeMenus = m.property("delocalizeMenus", switches.delocalizeValues);
			i18nExtension_ = static_cast<I18nExtension*>(extensions_->load(std::make_unique<I18nExtension>(std::move(*table), switches)));
		}
	}
	if (m.property("trackInstances", false)) {
		instanceTracker_ = static_cast<InstanceTrackerExtension*>(extensions_->load(std::make_unique<InstanceTrackerExtension>()));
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
	return analysisExtension_ == nullptr ? nullptr : &analysisExtension_->data();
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
	return analysisExtension_ == nullptr ? std::nullopt : analysisExtension_->recordAt(time);
}

const StringTable* Effect::stringTable() const
{
	return i18nExtension_ == nullptr ? nullptr : &i18nExtension_->table();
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
	RenderInfo full = info;
	full.resolvePage = services_->resolvePage();
	ParameterService& params = services_->parameters();
	if (services_->binding(kParameterIdColorSpace) != nullptr) {
		// A choice other than Automatic names the colourspace itself (Q-RESOLVE-028).
		Value choice;
		if (params.get(kParameterIdColorSpace, info.time, choice).ok()) {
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
		if (!params.get(id, info.time, value).ok()) {
			continue;
		}
		const ParameterSpec& spec = binding.spec;
		if (const RGB* color = value.tryAs<RGB>(); color != nullptr && (spec.alphaParameter != kParameterIdNone || spec.alpha != 1.0)) {
			double alpha = spec.alpha;
			Value source;
			if (spec.alphaParameter != kParameterIdNone && params.get(spec.alphaParameter, info.time, source).ok()) {
				alpha = source.toDouble(alpha);
			}
			value = RGBA{color->r, color->g, color->b, alpha};
		}
		builder.set(id, std::move(value));
	}
	builder.setLicense(LicenseState::Unknown);
	onBuildSnapshot(builder, full);
	SnapshotEvent event(builder);
	bus_->post(event);
	return builder.build();
}

Error Effect::flush()
{
	PlainEvent event(EventId::Flush);
	Error e = bus_->post(event);
	Error commit = services_->persistence().commit();
	return e ? e : commit;
}

OFXGRIP_NAMESPACE_END
