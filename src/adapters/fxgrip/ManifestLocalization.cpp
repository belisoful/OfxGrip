// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "ManifestFeatures.hpp"

#include <ofxgrip/adapters/fxgrip/Events.hpp>
#include <ofxgrip/adapters/fxgrip/Extension.hpp>
#include <ofxgrip/adapters/fxgrip/I18n.hpp>
#include <ofxgrip/adapters/fxgrip/Effect.hpp>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

/*! Localizes the parameter traffic of a manifest-based effect, which passes the event bus. */
class LocalizedTraffic final : public Extension {
public:
	explicit LocalizedTraffic(const Localization& localization) : localization_(localization) {}
	std::string name() const override { return "I18n"; }
	std::vector<EventId> interests() const override { return {EventId::ApiSetLabelPre, EventId::ApiGetLabel, EventId::ApiSetValuePre, EventId::ApiGetValue, EventId::ApiSetOptionsPre}; }

	void handle(Event& event) override
	{
		auto& api = static_cast<ApiEvent&>(event);
		const Localization::Switches& on = localization_.switches();
		const StringTable& table = localization_.table();
		const bool text = api.spec != nullptr && (api.spec->type == ParameterType::String || api.spec->type == ParameterType::Status || api.spec->type == ParameterType::Banner || api.spec->type == ParameterType::Capsule);
		switch (event.id) {
		case EventId::ApiSetLabelPre:
			if (on.localizeNames) {
				api.label = table.localize(api.label);
			}
			break;
		case EventId::ApiGetLabel:
			if (on.delocalizeNames) {
				api.label = table.delocalize(api.label);
			}
			break;
		case EventId::ApiSetValuePre:
			if (text) {
				localization_.localizeValue(api.value);
			}
			break;
		case EventId::ApiGetValue:
			if (text) {
				localization_.delocalizeValue(api.value);
			}
			break;
		case EventId::ApiSetOptionsPre:
			if (on.localizeMenus) {
				for (ChoiceOption& option : api.options) {
					option.label = table.localize(option.label.empty() ? option.key : option.label);
				}
			}
			break;
		default:
			break;
		}
	}

private:
	const Localization& localization_;
};

void localizeParameters(std::vector<ParameterSpec>& list, const StringTable& table)
{
	for (ParameterSpec& spec : list) {
		spec.label = table.localize(spec.label);
		if (!spec.hint.empty()) {
			spec.hint = table.localize(spec.hint);
		}
		for (ChoiceOption& option : spec.options) {
			option.label = table.localize(option.label.empty() ? option.key : option.label);
		}
		if (spec.type == ParameterType::String && spec.defaultValue.is<std::string>()) {
			spec.defaultValue = Value(table.localize(spec.defaultValue.as<std::string>()));
		}
		for (auto& [host, override] : spec.hosts) {
			if (override.label) {
				override.label = table.localize(*override.label);
			}
		}
		localizeParameters(spec.children, table);
	}
}

}  // namespace

void localizeManifest(EffectManifest& manifest, const StringTable& table)
{
	manifest.identity.name = table.localize(manifest.identity.name);
	if (!manifest.identity.shortName.empty()) {
		manifest.identity.shortName = table.localize(manifest.identity.shortName);
	}
	if (!manifest.identity.description.empty()) {
		manifest.identity.description = table.localize(manifest.identity.description);
	}
	if (!manifest.identity.grouping.empty()) {
		manifest.identity.grouping = table.localize(manifest.identity.grouping);
	}
	localizeParameters(manifest.parameters, table);
	manifest.about.name = table.localize(manifest.about.name);
	if (!manifest.about.mainText.empty()) {
		manifest.about.mainText = table.localize(manifest.about.mainText);
	}
	for (AboutEntry& entry : manifest.about.entries) {
		if (!entry.label.empty()) {
			entry.label = table.localize(entry.label);
		}
		if (!entry.dialogText.empty()) {
			entry.dialogText = table.localize(entry.dialogText);
		}
	}
	for (ManifestPreset& preset : manifest.presets) {
		preset.name = table.localize(preset.name);
	}
}

std::unique_ptr<Localization> manifestLocalization(Effect& effect)
{
	const EffectManifest& m = effect.manifest();
	std::optional<StringTable> table;
	if (m.property("internationalize", false)) {
		table = findStringTable(effect.services().identity().bundlePath, preferredLanguages());
	}
	if (!table) {
		return nullptr;
	}
	Localization::Switches switches;
	switches.delocalizeNames = m.property("delocalizeNames", true);
	switches.delocalizeValues = m.property("delocalizeValues", switches.delocalizeNames);
	switches.delocalizeMenus = m.property("delocalizeMenus", switches.delocalizeValues);
	return std::make_unique<Localization>(std::move(*table), switches);
}

std::unique_ptr<Extension> localizedTraffic(const Localization& localization)
{
	return std::make_unique<LocalizedTraffic>(localization);
}

OFXGRIP_FXGRIP_NAMESPACE_END
