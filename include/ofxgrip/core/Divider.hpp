// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Divider.hpp
	@brief A divider's layout: the line width as a fraction of the panel, and the margins.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripDividerData`. A divider declares its
	layout in its parameter meta under FxGrip's configuration keys:

	- `width` → the line width as a fraction of the panel, 0 to 1.
	- `margintop` → the space above the line, in points.
	- `marginbottom` → the space below the line, in points.

	OpenFX has no divider control, so a divider lowers to a disabled label whose line of box
	characters is `width` of the full line. The native window draws the full layout.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

/*! A divider's line width and margins. The defaults are FxGrip's. Introduced in OfxGrip 0.5.0. */
struct DividerLayout {
	/*! The height of the line itself, in points. */
	static constexpr std::uint16_t kLineHeight = 1;
	/*! The number of box characters in a full-width label line. */
	static constexpr std::size_t kFullLabelLength = 20;

	/*! The line width as a fraction of the panel, 0 to 1. The default is the golden ratio's
	    fractional part. */
	double width{0.6180339887498949};
	/*! The space above the line, in points. */
	std::uint16_t marginTop{7};
	/*! The space below the line, in points. */
	std::uint16_t marginBottom{12};

	/*! The layout a parameter's meta declares. An absent or non-numeric key keeps the default. A
	    width is clamped to 0 through 1 and a margin to 0 through 65535. */
	static DividerLayout fromMeta(const std::map<std::string, Value>& meta);
	/*! The total height: the top margin, the line, and the bottom margin. */
	int height() const noexcept { return marginTop + kLineHeight + marginBottom; }
	/*! Splits a total height between the margins, the odd point going below the line. A height
	    at or below the line's leaves no margin. */
	void setHeight(int total) noexcept;
	/*! The label an OpenFX host shows: `width` of `fullLength` box characters, at least one. */
	std::string labelLine(std::size_t fullLength = kFullLabelLength) const;
	/*! Writes the layout into a parameter's meta under the configuration keys. */
	void writeMeta(std::map<std::string, Value>& meta) const;

	bool operator==(const DividerLayout&) const = default;
};

OFXGRIP_NAMESPACE_END
