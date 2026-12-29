// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ActionMenu.hpp
	@brief The feature that gives a native effect a menu whose rows do something, such as applying a look.

	Introduced in OfxGrip 0.5.0. The menu shows its first row, which is its title. The user picks another
	row, the action runs, and the menu shows the first one again. The host neither saves nor undoes the
	menu. The parameters an action writes are one undo step.

	@code
	context.add<ofxgrip::ActionMenu>("looks", "Looks", std::vector<std::string>{"Apply a Look", "Neutral", "Faded"},
	    [this](ofxgrip::ImageEffect&, std::size_t row) { return applyLook(row); });
	@endcode
*/
#pragma once

#include <ofxgrip/ofx/components/Component.hpp>

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

class ActionMenu final : public Component {
public:
	/*! Runs a row, counted from the title at 0. */
	using Picked = std::function<Error(ImageEffect& effect, std::size_t row)>;

	/*! `name` is the parameter's name. `rows` starts with the title. */
	ActionMenu(std::string name, std::string label, std::vector<std::string> rows, Picked picked);

	void describe(ContextDescriptor& context) override;
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override;

private:
	std::string name_;
	std::string label_;
	std::vector<std::string> rows_;
	Picked picked_;
};

OFXGRIP_NAMESPACE_END
