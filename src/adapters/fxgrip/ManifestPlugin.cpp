// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "ManifestPlugin.hpp"

#include <ofxgrip/core/FontCatalog.hpp>
#include <ofxgrip/core/PathText.hpp>
#include <ofxgrip/adapters/fxgrip/I18n.hpp>
#include <ofxgrip/adapters/fxgrip/Plugin.hpp>
#include <ofxgrip/ofx/effect/FileLogger.hpp>
#include <ofxgrip/ofx/effect/FrameworkParams.hpp>

#include <utility>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

void throwIf(const Error& e)
{
	if (e) {
		throw OfxGripException(e);
	}
}

/*! Describes the effect without an object of the author's class. */
class ManifestDescriber final : public ImageEffect {
public:
	explicit ManifestDescriber(std::shared_ptr<ManifestPlugin> plugin) : plugin_(std::move(plugin)) {}
	void describe(EffectDescriptor& effect) override { plugin_->describe(effect); }
	void describeInContext(ContextDescriptor& context) override { plugin_->describeInContext(context); }
	Error render(RenderFrame&) override { return Error::make(ErrorCode::WrongPhase, "This object only describes the effect"); }

private:
	std::shared_ptr<ManifestPlugin> plugin_;
};

}  // namespace

ManifestPlugin::ManifestPlugin(std::shared_ptr<EffectFactory> factory, unsigned major) : factory_(std::move(factory)), manifest_(factory_->manifest())
{
	factory_->augmentManifest(manifest_);
	if (major != 0) {
		manifest_.version.major = major;
		manifest_.deprecatedMajors.clear();
	}
}

EffectVersion ManifestPlugin::version()
{
	const std::shared_ptr<ManifestPlugin> self = shared_from_this();
	EffectVersion version;
	version.registration.identifier = manifest_.identity.ofxId;
	version.registration.major = manifest_.version.major;
	version.registration.minor = manifest_.version.minor;
	version.registration.describer = [self] { return std::make_unique<ManifestDescriber>(self); };
	version.registration.onLoad = [self](const HostProfile& profile, LogService& log) { self->load(profile, log); };
	version.registration.onUnload = [self] { self->unload(); };
	version.make = [self]() -> std::unique_ptr<ImageEffect> {
		std::unique_ptr<Effect> effect = self->factory_->create();
		if (effect) {
			effect->setPlugin(self);
		}
		return effect;
	};
	return version;
}

std::vector<ParameterSpec> ManifestPlugin::parameters() const
{
	std::vector<ParameterSpec> all = manifest_.flattenedParameters();
	for (ParameterSpec& own : frameworkParameters(manifest_, factory_->allowsDebugFeatures())) {
		all.push_back(std::move(own));
	}
	return all;
}

Identity ManifestPlugin::newIdentity(const std::string& bundlePath)
{
	Identity identity;
	identity.pluginId = manifest_.identity.ofxId;
	identity.pluginUuid = manifest_.identity.uuid;
	identity.pluginVersion = manifest_.version;
	identity.instanceId = identity.pluginId + "#" + std::to_string(++instances_);
	identity.bundlePath = pathFromText(bundlePath);
	return identity;
}

void ManifestPlugin::load(const HostProfile& profile, LogService& log)
{
	log_ = &log;
	factory_->onLoad(profile, log);
	PlainEvent event(EventId::Load);
	throwIf(factory_->describeBus().post(event));
	// The manifest was copied at registration. A GPU path the factory withdrew at load is withdrawn
	// here too.
	const Capabilities& declared = factory_->manifest().capabilities;
	Capabilities& own = manifest_.capabilities;
	own.metalRender = own.metalRender && declared.metalRender;
	own.openCLRender = own.openCLRender && declared.openCLRender;
	own.cudaRender = own.cudaRender && declared.cudaRender;
	own.cudaStream = own.cudaStream && declared.cudaStream;
}

void ManifestPlugin::unload()
{
	PlainEvent event(EventId::Unload);
	factory_->describeBus().post(event, true);
	factory_->onUnload();
}

void ManifestPlugin::describe(EffectDescriptor& effect)
{
	if (!parametersAdded_) {
		// Once per version: the instances bind to this copy of the manifest.
		parametersAdded_ = true;
		ManifestEvent added(EventId::AddParameters, manifest_.parameters);
		throwIf(factory_->describeBus().post(added));
		manifest_.applyTargetPresetDefaults();
	}
	throwIf(manifest_.validate());
	DescribeEvent described(EventId::Describe, manifest_.identity.kind);
	throwIf(factory_->describeBus().post(described));

	std::lock_guard<std::mutex> lock(mutex_);
	declared_.clear();
	systemFonts_.reset();
	localized_.reset();
	if (manifest_.property("internationalize", false)) {
		if (const std::optional<StringTable> table = findStringTable(pathFromText(effect.bundlePath), preferredLanguages())) {
			localizeManifest(localized_.emplace(manifest_), *table);
		}
	}
	describeManifest(localized_ ? *localized_ : manifest_, effect);
}

const std::vector<std::string>& ManifestPlugin::systemFonts()
{
	if (!systemFonts_) {
		systemFonts_ = systemFontFamilies();
	}
	return *systemFonts_;
}

void ManifestPlugin::describeInContext(ContextDescriptor& context)
{
	const bool toHost = context.purpose() == DescribePurpose::Host;
	if (toHost) {
		DescribeEvent event(EventId::DescribeInContext, context.context());
		throwIf(factory_->describeBus().post(event));
	}
	std::lock_guard<std::mutex> lock(mutex_);
	const EffectManifest& manifest = localized_ ? *localized_ : manifest_;
	ManifestReport report;
	declareManifestClips(manifest, context, report);
	std::deque<ParamDeclaration>& declarations = FrameworkParams::declarations(context.params());
	if (const auto known = declared_.find(context.context()); known != declared_.end() && context.purpose() == DescribePurpose::Instance) {
		declarations = known->second;
		return;
	}
	ManifestSources sources;
	sources.parameters = manifest.flattenedParameters();
	for (ParameterSpec& own : frameworkParameters(manifest, factory_->allowsDebugFeatures())) {
		sources.parameters.push_back(std::move(own));
	}
	sources.bundlePath = pathFromText(context.bundlePath());
	sources.userSupportDirectory = defaultUserSupportDirectory(manifest_.identity.ofxId);
	sources.systemFonts = [this]() -> const std::vector<std::string>& { return systemFonts(); };
	sources.bus = toHost ? &factory_->describeBus() : nullptr;
	throwIf(declareManifestParameters(manifest, sources, context, report));
	if (context.purpose() != DescribePurpose::Check) {
		declared_[context.context()] = declarations;
	}
	if (toHost) {
		log(report);
	}
}

void ManifestPlugin::log(const ManifestReport& report) const
{
	if (log_ == nullptr) {
		return;
	}
	for (const std::string& omitted : report.omitted) {
		log_->info("Parameter omitted: " + omitted);
	}
	for (const std::string& warning : report.warnings) {
		log_->warning(warning);
	}
}

int registerEffectFactory(std::unique_ptr<EffectFactory> factory)
{
	if (!factory) {
		return -1;
	}
	const std::shared_ptr<EffectFactory> shared(std::move(factory));
	std::vector<EffectVersion> versions{std::make_shared<ManifestPlugin>(shared, 0)->version()};
	for (const unsigned major : shared->manifest().deprecatedMajors) {
		if (major != 0 && major < shared->manifest().version.major) {
			versions.push_back(std::make_shared<ManifestPlugin>(shared, major)->version());
		}
	}
	return registerEffectVersions(std::move(versions));
}

OFXGRIP_FXGRIP_NAMESPACE_END
