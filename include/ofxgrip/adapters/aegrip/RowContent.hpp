// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  RowContent.hpp
	@brief The contents of simple panels: a caption and a divider.

	Introduced in OfxGrip 0.5.0. AEGrip also has a row that opens a dialog for a text. OfxGrip has no such
	dialog, and OpenFX has a text parameter that the host edits, so the row is left out.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Namespace.hpp>
#include <ofxgrip/core/Divider.hpp>
#include <ofxgrip/core/ViewContent.hpp>

#include <cstdint>
#include <string>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

using ofxgrip::DividerLayout;
using ofxgrip::DrawKit;
using ofxgrip::ViewContent;

/*! How a caption looks. */
enum class CaptionStyle : std::uint8_t {
	Plain = 0,  /*!< At the left, in the panel's text color. */
	Banner,     /*!< In the middle of a filled band. */
};

/*! A text the user cannot edit. */
class CaptionRow final : public ViewContent {
public:
	explicit CaptionRow(CaptionStyle style = CaptionStyle::Plain) : style_(style) {}
	const std::string& text() const noexcept { return text_; }
	void setText(std::string text);
	void draw(DrawKit& kit) override;

private:
	CaptionStyle style_;
	std::string text_;
};

/*! A line across the row. */
class DividerRow final : public ViewContent {
public:
	explicit DividerRow(DividerLayout layout) : layout_(layout) {}
	void draw(DrawKit& kit) override;

private:
	DividerLayout layout_;
};

/*! The text's first line, cut to a width, with an ellipsis where something is missing. */
std::string fittingText(DrawKit& kit, const std::string& utf8, double width);

OFXGRIP_AEGRIP_NAMESPACE_END
