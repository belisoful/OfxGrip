// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/features/About.hpp>

#include "Menu.hpp"

OFXGRIP_NAMESPACE_BEGIN

std::string About::label(const AboutMenu& menu)
{
	return menu.name.empty() ? std::string("About") : menu.name;
}

std::vector<ChoiceOption> About::rows(const AboutMenu& menu)
{
	std::vector<ChoiceOption> options;
	options.push_back({"about", menu.mainText.empty() ? label(menu) : menu.mainText});
	int separators = 0;
	int rows = 0;
	for (const AboutEntry& entry : menu.entries) {
		++rows;
		switch (entry.kind) {
		case AboutEntry::Kind::Separator:
			options.push_back({"separator" + std::to_string(++separators), "\xE2\x94\x80\xE2\x94\x80\xE2\x94\x80\xE2\x94\x80"});
			break;
		case AboutEntry::Kind::Link:
			options.push_back({"link" + std::to_string(rows), entry.label});
			break;
		case AboutEntry::Kind::Text:
			options.push_back({"text" + std::to_string(rows), entry.label});
			break;
		case AboutEntry::Kind::Dialog:
			options.push_back({"dialog" + std::to_string(rows), entry.label + "..."});
			break;
		}
	}
	return options;
}

void About::describe(ContextDescriptor& context)
{
	declareMenu(context, kParamName, label(menu_), rows(menu_));
}

Error About::created(ImageEffect& effect)
{
	effect_ = &effect;
	return Error::none();
}

void About::destroyed(ImageEffect&) noexcept
{
	effect_ = nullptr;
}

Error About::changed(ImageEffect& effect, const InstanceChangedArgs& change)
{
	runPickedRow(effect, change, kParamName, [this](std::size_t row) {
		if (row <= menu_.entries.size()) {
			activate(menu_.entries[row - 1]);
		}
	});
	return Error::none();
}

bool About::openLink(ImageEffect& effect, const std::string& url)
{
	return effect.host().paths().openUrl(url);
}

void About::activate(const AboutEntry& entry)
{
	if (effect_ == nullptr) {
		return;
	}
	FeedbackService& feedback = effect_->host().feedback();
	switch (entry.kind) {
	case AboutEntry::Kind::Link: {
		std::vector<std::string> urls{entry.url};
		urls.insert(urls.end(), entry.fallbacks.begin(), entry.fallbacks.end());
		for (const std::string& url : urls) {
			if (!url.empty() && openLink(*effect_, url)) {
				opened_.push_back(url);
				return;
			}
		}
		feedback.message(MessageKind::Message, "ofxgrip.about.link", entry.label + ": " + entry.url);
		return;
	}
	case AboutEntry::Kind::Dialog:
		feedback.message(MessageKind::Message, "ofxgrip.about.dialog", entry.dialogText.empty() ? entry.label : entry.dialogText);
		return;
	case AboutEntry::Kind::Text:
	case AboutEntry::Kind::Separator:
		return;
	}
}

OFXGRIP_NAMESPACE_END
