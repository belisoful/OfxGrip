// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/components/FontMenu.hpp>

#include <ofxgrip/core/FontCatalog.hpp>
#include <ofxgrip/ofx/api/Names.hpp>
#include <ofxgrip/ofx/effect/FrameworkParams.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include "ofxParam.h"

#include <algorithm>

OFXGRIP_NAMESPACE_BEGIN

std::string fontFamilyParameter(std::string_view menu)
{
	return "ofxgrip_family_" + std::string(menu);
}

void FontMenu::describe(ContextDescriptor& context)
{
	const auto shown = [](const std::string& name) { return !name.empty() && sanitizeLabel(name, true) == name; };
	// A font may be installed while the host runs, and an instance declares what the host was told.
	if (const ParamDeclaration* described = context.described(options_.parameter)) {
		for (const ChoiceEntry& entry : described->options) {
			families_.push_back(entry.label);
		}
	} else {
		families_ = systemFontFamilies();
		std::erase_if(families_, [&](const std::string& name) { return !shown(name); });
	}
	if (families_.empty()) {
		families_.push_back(shown(options_.family) ? options_.family : "Default");
	}
	const auto found = std::find(families_.begin(), families_.end(), options_.family);
	const std::size_t index = found == families_.end() ? 0 : static_cast<std::size_t>(found - families_.begin());

	const bool named = context.host().capabilities.supportsStrChoice;
	ParamDeclaration& menu = FrameworkParams::declare(context.params(), options_.parameter, named ? ParamType::StrChoice : ParamType::Choice, options_.id);
	menu.label = options_.label;
	menu.parent = options_.parent.name;
	menu.animates = false;
	for (const std::string& family : families_) {
		menu.options.push_back({family, family, std::nullopt});
	}
	if (named) {
		menu.defaultValue = Value(families_[index]);
	} else {
		menu.defaultValue = Value(static_cast<int>(index));
		ParamDeclaration& stored = FrameworkParams::declare(context.params(), fontFamilyParameter(options_.parameter), ParamType::String);
		stored.label = options_.label;
		stored.parent = options_.parent.name;
		stored.secret = true;
		stored.animates = false;
		stored.evaluateOnChange = false;
		stored.defaultValue = Value(families_[index]);
	}
}

Error FontMenu::storeFamily(ImageEffect& effect)
{
	Value index;
	Value stored;
	if (Error e = effect.params().read(menu_.id, std::nullopt, index)) {
		return e;
	}
	const std::size_t at = static_cast<std::size_t>(std::max(index.toInt(0), 0));
	if (at >= families_.size() || (effect.params().read(stored_.id, std::nullopt, stored).ok() && stored == Value(families_[at]))) {
		return Error::none();
	}
	return effect.params().write(stored_.id, std::nullopt, Value(families_[at]));
}

Error FontMenu::created(ImageEffect& effect)
{
	menu_ = effect.params().handle(options_.parameter);
	stored_ = effect.params().handle(fontFamilyParameter(options_.parameter));
	if (!stored_) {
		return Error::none();
	}
	// The host keeps the entries of its description, which may be older than this list.
	if (std::vector<std::string> entries = effect.params().properties(menu_).getStrings(kOfxParamPropChoiceOption); !entries.empty()) {
		families_ = std::move(entries);
	}
	Value stored;
	if (Error e = effect.params().read(stored_.id, std::nullopt, stored)) {
		return e;
	}
	const std::string name = stored.is<std::string>() ? stored.as<std::string>() : std::string();
	if (name.empty()) {
		return storeFamily(effect);
	}
	const auto found = std::find(families_.begin(), families_.end(), name);
	if (found == families_.end()) {
		effect.host().log().warning("The font family " + name + " of " + menu_.name + " is not installed");
		return Error::none();
	}
	const Value index(static_cast<int>(found - families_.begin()));
	Value current;
	if (effect.params().read(menu_.id, std::nullopt, current).ok() && current == index) {
		return Error::none();
	}
	return effect.params().write(menu_.id, std::nullopt, index);
}

Error FontMenu::changed(ImageEffect& effect, const InstanceChangedArgs& change)
{
	return stored_ && !change.isClip && change.name == menu_.name ? storeFamily(effect) : Error::none();
}

void FontMenu::buildSnapshot(ImageEffect&, RenderSnapshotBuilder& builder)
{
	if (!stored_) {
		return;
	}
	const int index = builder.snapshot().integer(menu_.id, -1);
	if (index >= 0 && static_cast<std::size_t>(index) < families_.size()) {
		builder.set(menu_.id, Value(families_[static_cast<std::size_t>(index)]));
	}
}

OFXGRIP_NAMESPACE_END
