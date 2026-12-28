// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/features/Localization.hpp>

#include <ofxgrip/core/PathText.hpp>

#include <ofxgrip/ofx/effect/EffectDescriptor.hpp>
#include <ofxgrip/ofx/effect/FrameworkParams.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>
#include <ofxgrip/ofx/effect/ParamSet.hpp>

OFXGRIP_NAMESPACE_BEGIN

namespace {

StringTable tableOf(const std::string& bundlePath)
{
	return findStringTable(pathFromText(bundlePath), preferredLanguages()).value_or(StringTable{});
}

void localizeText(std::string& text, const StringTable& table)
{
	if (!text.empty()) {
		text = table.localize(text);
	}
}

void localizeEntries(std::vector<ChoiceEntry>& entries, const StringTable& table)
{
	for (ChoiceEntry& entry : entries) {
		entry.label = table.localize(entry.label.empty() ? entry.value : entry.label);
	}
}

}  // namespace

/*! Localizes what a native instance writes, and turns what it reads back into keys. */
class Localization::Traffic final : public ParamObserver {
public:
	explicit Traffic(const Localization& localization) : localization_(localization) {}

	Error beforeWrite(const ParamDeclaration& param, std::optional<Time>, Value& value, bool&) override
	{
		if (param.type == ParamType::String) {
			localization_.localizeValue(value);
		}
		return Error::none();
	}
	void afterRead(const ParamDeclaration& param, std::optional<Time>, Value& value) override
	{
		if (param.type == ParamType::String) {
			localization_.delocalizeValue(value);
		}
	}
	Error beforeControlChange(const ParamDeclaration&, ParamControlChange& change, bool&) override
	{
		if (change.label && localization_.switches_.localizeNames) {
			change.label = localization_.table_.localize(*change.label);
		}
		if (change.options && localization_.switches_.localizeMenus) {
			localizeEntries(*change.options, localization_.table_);
		}
		return Error::none();
	}

private:
	const Localization& localization_;
};

Localization::Localization() = default;
Localization::~Localization() = default;

Localization::Localization(StringTable table) : table_(std::move(table)), given_(true) {}

Localization::Localization(StringTable table, Switches switches) : table_(std::move(table)), switches_(switches), given_(true) {}

void Localization::localize(EffectDescriptor& effect)
{
	const StringTable table = tableOf(effect.bundlePath);
	for (std::string* text : {&effect.label, &effect.shortLabel, &effect.grouping, &effect.description}) {
		localizeText(*text, table);
	}
}

void Localization::describe(ContextDescriptor& context)
{
	if (!given_) {
		table_ = tableOf(context.bundlePath());
	}
}

void Localization::described(ContextDescriptor& context)
{
	for (ParamDeclaration& param : FrameworkParams::declarations(context.params())) {
		if (switches_.localizeNames) {
			// A parameter without a label shows its name.
			param.label = table_.localize(param.label.empty() ? param.name : param.label);
			localizeText(param.hint, table_);
		}
		if (switches_.localizeMenus) {
			localizeEntries(param.options, table_);
		}
		if (param.type == ParamType::String) {
			localizeValue(param.defaultValue);
		}
	}
	for (const ClipDeclaration& clip : context.clips()) {
		if (switches_.localizeNames) {
			context.clip(clip.name).label(table_.localize(clip.label.empty() ? clip.name : clip.label));
		}
	}
}

Error Localization::created(ImageEffect& effect)
{
	traffic_ = std::make_unique<Traffic>(*this);
	effect.params().addObserver(*traffic_);
	return Error::none();
}

void Localization::localizeValue(Value& value) const
{
	if (switches_.localizeValues && value.is<std::string>()) {
		value = Value(table_.localize(value.as<std::string>()));
	}
}

void Localization::delocalizeValue(Value& value) const
{
	if (switches_.delocalizeValues && value.is<std::string>()) {
		value = Value(table_.delocalize(value.as<std::string>()));
	}
}

OFXGRIP_NAMESPACE_END
