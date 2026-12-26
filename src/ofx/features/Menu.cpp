// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Menu.hpp"

#include <ofxgrip/ofx/effect/FrameworkParams.hpp>

OFXGRIP_NAMESPACE_BEGIN

void declareMenu(ContextDescriptor& context, const char* name, const std::string& label, const std::vector<ChoiceOption>& rows)
{
	ChoiceBuilder menu = FrameworkParams::addChoice(context.params(), name);
	menu.label(label).animates(false).evaluateOnChange(false).canUndo(false).persistent(false);
	for (const ChoiceOption& row : rows) {
		menu.option(row.label);
	}
}

OFXGRIP_NAMESPACE_END
