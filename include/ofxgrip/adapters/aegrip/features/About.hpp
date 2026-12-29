// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  About.hpp
	@brief The About menu of an effect: links, texts, and dialogs.

	Introduced in OfxGrip 0.5.0. Each applied effect gets OfxGrip's `About` component, whose menu is the
	choice `ofxgrip_about`. A row opens a page or shows a text.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/EffectFeature.hpp>
#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/ofx/features/AboutMenu.hpp>

#include <memory>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

using ofxgrip::AboutEntry;
using ofxgrip::AboutMenu;
using ofxgrip::PathService;

/*! The About menu. */
class About final : public EffectFeature {
public:
	/*! `paths` opens the links. Without one, the applied effect's own service does. */
	explicit About(AboutMenu menu, std::shared_ptr<PathService> paths = nullptr) : menu_(std::move(menu)), paths_(std::move(paths)) {}

	void setup(EffectDescriptor& descriptor) override;
	const AboutMenu& menu() const noexcept { return menu_; }

private:
	AboutMenu menu_;
	std::shared_ptr<PathService> paths_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
