// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ColorSpaceMenu.hpp
	@brief The block that lets the user name the colourspace of an effect's frames.

	Introduced in OfxGrip 0.5.0. An effect that sets `EffectDescriptor::colourManagement` reads the
	name the host gives. A host can give none (Q-RESOLVE-028), and this menu then supplies it. The
	first entry is Automatic, which follows the host. A choice replaces `RenderInfo::colourspace` in
	the snapshot, so a kernel converts from the chosen space and back.
*/
#pragma once

#include <ofxgrip/ofx/components/Component.hpp>
#include <ofxgrip/ofx/components/Priority.hpp>
#include <ofxgrip/ofx/effect/ParamDeclaration.hpp>

#include <string>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

struct ColorSpaceMenuOptions {
	std::string parameter{"colorSpace"};
	GroupParam parent{};
};

class ColorSpaceMenu : public Component {
public:
	explicit ColorSpaceMenu(ColorSpaceMenuOptions options = {}) : options_(std::move(options)) {}

	/*! First, so the other components build their share of the snapshot with the chosen name. */
	int priority() const noexcept override { return kPriorityFirst; }
	void describe(ContextDescriptor& context) override;
	void buildSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder) override;

private:
	ColorSpaceMenuOptions options_;
	ChoiceParam menu_;
};

OFXGRIP_NAMESPACE_END
