// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Localization.hpp
	@brief The feature that shows an effect in the user's language through the string table of its
	       bundle.

	Introduced in OfxGrip 0.5.0. The effect is written with the keys of the table as its text. The host
	gets the display strings: labels, hints, the entries of a choice, and the defaults of the text
	parameters. An instance keeps the keys. A label, a text value, or the entries of a choice that the
	effect writes are localized on the way to the host, and a text value it reads turns back into its
	key. A bundle without a table leaves the effect as it is.

	A native effect localizes its descriptor and each context:

	@code
	void describe(EffectDescriptor& effect) override
	{
		effect.label = "Gain";
		Localization::localize(effect);
	}
	void describeInContext(ContextDescriptor& context) override
	{
		context.add<Localization>();
	}
	@endcode
*/
#pragma once

#include <ofxgrip/ofx/components/Priority.hpp>
#include <ofxgrip/core/StringTable.hpp>
#include <ofxgrip/ofx/components/Component.hpp>

#include <memory>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

struct EffectDescriptor;
class ParamObserver;

class Localization : public Component {
public:
	struct Switches {
		bool localizeNames{true};
		bool localizeValues{true};
		bool localizeMenus{true};
		bool delocalizeNames{true};
		bool delocalizeValues{true};
		bool delocalizeMenus{true};
	};
	static constexpr int kPriority = kPriorityFirst;

	/*! Reads the table of the bundle, in the first of the user's languages that has one. */
	Localization();
	explicit Localization(StringTable table);
	Localization(StringTable table, Switches switches);
	~Localization() override;

	/*! Localizes the names of an effect through the table of its bundle. Call it last in
	    `describe`. */
	static void localize(EffectDescriptor& effect);

	int priority() const noexcept override { return kPriority; }
	void describe(ContextDescriptor& context) override;
	void described(ContextDescriptor& context) override;
	Error created(ImageEffect& effect) override;

	/*! Turns a text from its key into the display string, or back, where the switch is on. */
	void localizeValue(Value& value) const;
	void delocalizeValue(Value& value) const;

	const StringTable& table() const noexcept { return table_; }
	const Switches& switches() const noexcept { return switches_; }

private:
	class Traffic;
	StringTable table_;
	Switches switches_;
	bool given_{false};
	std::unique_ptr<ParamObserver> traffic_;
};

OFXGRIP_NAMESPACE_END
