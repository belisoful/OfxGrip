// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  About.hpp
	@brief The feature that shows an About menu, whose rows open links or show dialogs.

	Introduced in OfxGrip 0.5.0. The menu is a choice named `ofxgrip_about`. Its first row is the main
	text or the menu's name, and the entries follow in order. A picked row runs its action, and the
	menu returns to the first row. A native effect gets the parameter where it adds the feature.
*/
#pragma once

#include <ofxgrip/core/ParameterType.hpp>
#include <ofxgrip/ofx/features/AboutMenu.hpp>
#include <ofxgrip/ofx/components/Component.hpp>

#include <string>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

class About : public Component {
public:
	static constexpr const char* kParamName = "ofxgrip_about";
	static constexpr int kPriority = -12;

	explicit About(AboutMenu menu) : menu_(std::move(menu)) {}

	int priority() const noexcept override { return kPriority; }
	void describe(ContextDescriptor& context) override;
	Error created(ImageEffect& effect) override;
	void destroyed(ImageEffect& effect) noexcept override;
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override;

	const AboutMenu& menu() const noexcept { return menu_; }
	/*! The links opened so far. */
	const std::vector<std::string>& opened() const noexcept { return opened_; }
	/*! Opens an entry's link, trying the fallbacks when the first fails, or shows its dialog. A text
	    and a separator do nothing, and so does a call outside an instance's life. */
	void activate(const AboutEntry& entry);

	/*! The label of the menu's control. */
	static std::string label(const AboutMenu& menu);
	/*! The rows of a menu, with a key for each. */
	static std::vector<ChoiceOption> rows(const AboutMenu& menu);

protected:
	/*! Opens a link in the user's browser. */
	virtual bool openLink(ImageEffect& effect, const std::string& url);

private:
	AboutMenu menu_;
	std::vector<std::string> opened_;
	ImageEffect* effect_{nullptr};
};

OFXGRIP_NAMESPACE_END
