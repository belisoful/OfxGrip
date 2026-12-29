// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Localization.hpp
	@brief Shows the names and texts of the parameters in the user's language.

	Introduced in OfxGrip 0.5.0. A declared name, label, or entry is the key of a `.strings` table
	(`core/StringTable.hpp`). Each applied effect gets OfxGrip's `Localization` component, which hands the
	host the translations. The declaration keeps the keys. A text without a translation stays as it is, and
	so does the effect's own name.

	A name has at most 31 bytes in a declaration, and a popup's label holds no `|`. A text that was brought
	into that form finds the translation of the whole one, unless two keys share the form. The switch that
	shows a parameter's control has the translated name in its label, or the translation of the whole
	label, such as `Show Levels Control`.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/EffectFeature.hpp>
#include <ofxgrip/core/StringTable.hpp>

#include <optional>
#include <set>
#include <string>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! The feature. */
class Localization final : public EffectFeature {
public:
	static constexpr int kPriority = kPriorityLast;

	/*! Uses the table of the plug-in's bundle, in the first of the user's languages that has one. */
	Localization() = default;
	explicit Localization(StringTable table) : table_(std::move(table)) {}

	int priority() const noexcept override { return kPriority; }
	void setup(EffectDescriptor& descriptor) override;
	void paramsDeclared(ParamDeclarations& params) override;

	/*! The table the constructor got. Empty for the one of the bundle, which each applied effect finds. */
	const StringTable& table() const noexcept;
	/*! The table with a key added for each declared text that is a shorter form of one, and for the label
	    of each translated parameter's switch. */
	StringTable completed(StringTable table) const;

private:
	std::optional<StringTable> table_;
	std::set<std::string> names_;
	std::set<std::string> entries_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
