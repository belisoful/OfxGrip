// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/features/FontMenu.hpp>

#include "../EffectAdapter.hpp"

#include <ofxgrip/core/FontCatalog.hpp>

#include <algorithm>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! Moves the popup of an opened project to the kept name. */
class FontMenu::Follower final : public Component {
public:
	explicit Follower(const FontMenu& menu) : menu_(menu) {}
	Error created(ImageEffect& effect) override
	{
		EffectAdapter& adapter = static_cast<EffectAdapter&>(effect);
		const ParamTable& table = adapter.declaration().params();
		ParamWriter params(table, adapter.paramHost());
		const std::string name = menu_.family(params);
		const std::vector<PopupEntry>& entries = table.find(menu_.menu_.id)->entries;
		const bool listed = std::any_of(entries.begin(), entries.end(), [&](const PopupEntry& entry) { return entry.key == name; });
		if (!listed) {
			effect.host().log().warning("The font family " + name + " is not installed");
			return Error::none();
		}
		return params.entry(menu_.menu_) == name ? Error::none() : params.setEntry(menu_.menu_, name);
	}

private:
	const FontMenu& menu_;
};

void FontMenu::setup(EffectDescriptor& descriptor)
{
	descriptor.components.push_back([this](ContextDescriptor& context) { static_cast<void>(context.add<Follower>(*this)); });
}

void FontMenu::declare(ParamDeclarations& params)
{
	std::vector<std::string> families = spec_.families.empty() ? systemFontFamilies() : spec_.families;
	if (std::find(families.begin(), families.end(), spec_.family) == families.end()) {
		families.insert(families.begin(), spec_.family);
	}
	std::vector<PopupEntry> entries;
	entries.reserve(families.size());
	for (const std::string& family : families) {
		entries.push_back({family, family});
	}
	menu_ = params.popup(spec_.id, spec_.name, std::move(entries)).defaultEntry(spec_.family).notAnimated().notifies();
	name_ = params.arbitrary<FontFamily>(spec_.familyId, "Font Family").defaultValue(FontFamily{spec_.family}).notAnimated().hidden();
}

Error FontMenu::paramChanged(ParamChange& change) const
{
	if (!change.is(menu_)) {
		return Error::none();
	}
	return change.set(name_, FontFamily{change.entry(menu_)});
}

std::string FontMenu::family(const PreRender& pre) const
{
	return pre.value(name_).name;
}

std::string FontMenu::family(const ParamReader& params) const
{
	return params.value(name_).name;
}

OFXGRIP_AEGRIP_NAMESPACE_END
