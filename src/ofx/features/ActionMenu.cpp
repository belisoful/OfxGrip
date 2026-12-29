// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/features/ActionMenu.hpp>

#include "Menu.hpp"

#include <ofxgrip/ofx/effect/ImageEffect.hpp>

OFXGRIP_NAMESPACE_BEGIN

ActionMenu::ActionMenu(std::string name, std::string label, std::vector<std::string> rows, Picked picked)
: name_(std::move(name)), label_(std::move(label)), rows_(std::move(rows)), picked_(std::move(picked))
{
}

void ActionMenu::describe(ContextDescriptor& context)
{
	std::vector<ChoiceOption> options;
	for (const std::string& row : rows_) {
		options.push_back({row, row});
	}
	declareMenu(context, name_.c_str(), label_, options);
}

Error ActionMenu::changed(ImageEffect& effect, const InstanceChangedArgs& change)
{
	Error error;
	runPickedRow(effect, change, name_.c_str(), [&](std::size_t row) {
		if (picked_ && row < rows_.size()) {
			const ParamSet::Edit undo(effect.params(), rows_[row]);
			error = picked_(effect, row);
		}
	});
	return error;
}

OFXGRIP_NAMESPACE_END
