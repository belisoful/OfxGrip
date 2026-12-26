// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/components/ColorSpaceMenu.hpp>

#include <ofxgrip/core/ColorGamut.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

OFXGRIP_NAMESPACE_BEGIN

void ColorSpaceMenu::describe(ContextDescriptor& context)
{
	ChoiceBuilder menu = context.params().addChoice(options_.parameter);
	menu.label("Color Space").hint("The color space of the frames. Automatic follows the host").animates(false).parent(options_.parent);
	menu.option("Automatic");
	for (const ColorSpaceChoice& choice : colorSpaceChoices()) {
		menu.option(std::string(choice.label));
	}
	menu_ = menu.defaultIndex(0);
}

void ColorSpaceMenu::buildSnapshot(ImageEffect&, RenderSnapshotBuilder& builder)
{
	const std::string_view chosen = colorSpaceOfMenuEntry(menu_.in(builder.snapshot()));
	if (!chosen.empty()) {
		RenderInfo info = builder.info();
		info.colourspace = std::string(chosen);
		builder.setInfo(std::move(info));
	}
}

OFXGRIP_NAMESPACE_END
