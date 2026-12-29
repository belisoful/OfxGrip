// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/RowContent.hpp>

#include <algorithm>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

constexpr double kPadding = 6;
constexpr OverlayColor kBox{0.12f, 0.12f, 0.12f, 1};
constexpr OverlayColor kBand{0.25f, 0.25f, 0.25f, 1};
constexpr OverlayColor kEdge{0.4f, 0.4f, 0.4f, 1};

}  // namespace

std::string fittingText(DrawKit& kit, const std::string& utf8, double width)
{
	static constexpr const char* kEllipsis = "\xE2\x80\xA6";
	const std::size_t line = utf8.find_first_of("\r\n");
	std::string text = utf8.substr(0, line);
	bool isCut = line != std::string::npos;
	const auto shown = [&] { return isCut ? text + kEllipsis : text; };
	while (!text.empty() && kit.textSize(shown()).x > width) {
		isCut = true;
		// A character's later bytes start with the bits 10.
		do {
			const bool isLater = (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80;
			text.pop_back();
			if (!isLater) {
				break;
			}
		} while (!text.empty());
	}
	return shown();
}

void TextRow::setText(std::string text)
{
	if (text != text_) {
		text_ = std::move(text);
		redraw();
	}
}

void TextRow::draw(DrawKit& kit)
{
	const Point2D corner{static_cast<double>(size().width), static_cast<double>(size().height)};
	kit.setColor(kBox);
	kit.rectangle({0, 0}, corner);
	kit.setColor(kEdge);
	kit.setLineWidth(1);
	kit.lineLoop({{0.5, 0.5}, {corner.x - 0.5, 0.5}, {corner.x - 0.5, corner.y - 0.5}, {0.5, corner.y - 0.5}});
	kit.setColor(kit.standardColor(OverlayColorRole::Text));
	const std::string shown = fittingText(kit, text_, corner.x - 2 * kPadding);
	kit.text(shown, {kPadding, (corner.y - kit.textSize(shown).y) / 2}, OverlayTextAlign::LeftBottom);
}

void CaptionRow::setText(std::string text)
{
	if (text != text_) {
		text_ = std::move(text);
		redraw();
	}
}

void CaptionRow::draw(DrawKit& kit)
{
	const double width = size().width;
	const double height = size().height;
	if (style_ != CaptionStyle::Plain) {
		kit.setColor(kBand);
		kit.rectangle({0, 0}, {width, height});
	}
	kit.setColor(kit.standardColor(OverlayColorRole::Text));
	const double inset = style_ == CaptionStyle::Plain ? 0 : kPadding;
	const std::string text = fittingText(kit, text_, width - 2 * inset);
	if (text.empty()) {
		return;
	}
	if (style_ == CaptionStyle::Banner) {
		kit.text(text, {width / 2, height / 2}, OverlayTextAlign::Center);
	} else {
		kit.text(text, {inset, (height - kit.textSize(text).y) / 2}, OverlayTextAlign::LeftBottom);
	}
}

void DividerRow::draw(DrawKit& kit)
{
	const double width = size().width * layout_.width;
	const double left = (size().width - width) / 2;
	const double top = size().height - static_cast<double>(layout_.marginTop);
	kit.setColor(kEdge);
	kit.rectangle({left, top - DividerLayout::kLineHeight}, {left + width, top});
}

OFXGRIP_AEGRIP_NAMESPACE_END
