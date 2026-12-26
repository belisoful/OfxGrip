// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "ManifestFeatures.hpp"

#include <ofxgrip/ofx/features/SceneReading.hpp>

#include <ofxgrip/adapters/fxgrip/SceneExtension.hpp>
#include <ofxgrip/adapters/fxgrip/Descriptor.hpp>
#include <ofxgrip/adapters/fxgrip/Effect.hpp>

#include <set>
#include <string>
#include <utility>
#include <vector>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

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
	const SceneSource source{
	    [&](const std::string& name) { return parameters.idForKey(name) != kParameterIdNone; },
	    [&](const std::string& name, Time at, Value& value) { return parameters.get(parameters.idForKey(name), at, value); },
	};
	return captureScene(source, time, frameRate, out);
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

OFXGRIP_FXGRIP_NAMESPACE_END
