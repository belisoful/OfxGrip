// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/features/Localization.hpp>

#include "../ParameterMap.hpp"

#include <ofxgrip/core/PathText.hpp>
#include <ofxgrip/ofx/features/Localization.hpp>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

/*! The text cut to the length of a name, between two characters. */
std::string cutToName(std::string text)
{
	if (text.size() > kMaxNameBytes) {
		std::size_t size = kMaxNameBytes;
		while (size > 0 && (static_cast<unsigned char>(text[size]) & 0xC0) == 0x80) {
			--size;
		}
		text.resize(size);
	}
	return text;
}

/*! Adds each text whose whole form is a key of the table. */
template <typename Form>
void complete(StringTable& table, const StringTable& given, const std::set<std::string>& texts, const Form& form)
{
	for (const std::string& text : texts) {
		if (given.has(text)) {
			continue;
		}
		const std::string* match = nullptr;
		int matches = 0;
		for (const auto& [key, value] : given.entries()) {
			if (form(key) == text) {
				match = &value;
				++matches;
			}
		}
		if (matches == 1) {
			table.set(text, *match);
		}
	}
}

}  // namespace

void Localization::setup(EffectDescriptor& descriptor)
{
	descriptor.components.push_back([this](ContextDescriptor& context) {
		StringTable table = table_ ? *table_ : ofxgrip::findStringTable(ofxgrip::pathFromText(context.bundlePath()), ofxgrip::preferredLanguages()).value_or(StringTable{});
		static_cast<void>(context.add<ofxgrip::Localization>(completed(std::move(table))));
	});
}

const StringTable& Localization::table() const noexcept
{
	static const StringTable none;
	return table_ ? *table_ : none;
}

void Localization::paramsDeclared(ParamDeclarations& params)
{
	for (const ParamSpec& spec : params.specs()) {
		names_.insert(spec.name);
		names_.insert(spec.label);
		for (const PopupEntry& entry : spec.entries) {
			entries_.insert(entry.label);
		}
	}
	names_.erase(std::string());
	entries_.erase(std::string());
}

StringTable Localization::completed(StringTable table) const
{
	const StringTable given = table;
	complete(table, given, names_, cutToName);
	complete(table, given, entries_, popupLabel);
	// The switch of a control names the parameter inside a label of its own.
	const StringTable names = table;
	for (const std::string& name : names_) {
		for (const auto& label : {&ParameterMap::controlSwitchLabel, &ParameterMap::pathSwitchLabel}) {
			if (names.has(name) && !names.has(label(name))) {
				table.set(label(name), label(names.localize(name)));
			}
		}
	}
	return table;
}

OFXGRIP_AEGRIP_NAMESPACE_END
