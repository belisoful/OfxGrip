// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  RowContent.hpp
	@brief The contents of simple panels: a line of text, a caption, and a divider.

	Introduced in OfxGrip 0.5.0. In AEGrip a click on a text row opens a dialog that edits the text. OpenFX
	has a text parameter that the host edits, so the row shows the text and nothing more.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Namespace.hpp>
#include <ofxgrip/core/Divider.hpp>
#include <ofxgrip/core/ViewContent.hpp>

#include <cstdint>
#include <functional>
#include <string>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! A text in a box. */
class TextRow final : public ViewContent {
public:
	/*! The title of AEGrip's dialog, and whether it takes lines. They change nothing here. */
	std::string title;
	bool multiline{false};
	/*! Never runs, because the row edits nothing. */
	std::function<void(const std::string&)> onCommit;

	const std::string& text() const noexcept { return text_; }
	void setText(std::string text);
	void draw(DrawKit& kit) override;

private:
	std::string text_;
};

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
