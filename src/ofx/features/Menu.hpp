// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Menu.hpp
	@brief A choice of the framework that runs an action for each row and returns to its first row.
*/
#pragma once

#include "../effect/InstanceActions.hpp"

#include <ofxgrip/core/ParameterType.hpp>

#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! Declares the menu. It keeps no state, and the host neither saves nor undoes it. */
void declareMenu(ContextDescriptor& context, const char* name, const std::string& label, const std::vector<ChoiceOption>& rows);

/*! Runs `act` with the row the user picked, when the change is one of this menu. */
template <typename Act>
void runPickedRow(ImageEffect& effect, const InstanceChangedArgs& change, const char* name, const Act& act)
{
	if (change.isClip || change.name != name || change.reason == ChangeReason::PluginEdited) {
		return;
	}
	ParamAccess& params = InstanceActions::paramAccess(effect);
	Value picked;
	if (params.read(name, std::nullopt, picked)) {
		return;
	}
	const int row = picked.toInt(0);
	if (row > 0) {
		act(static_cast<std::size_t>(row));
	}
	if (row != 0) {
		params.write(name, Value(0));
	}
}

OFXGRIP_NAMESPACE_END
