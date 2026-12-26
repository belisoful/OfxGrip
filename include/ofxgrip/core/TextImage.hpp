// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  TextImage.hpp
	@brief Rasterizes text into an image.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripTextImage` without the Metal upload: the
	text is drawn into a premultiplied 8-bit RGBA image in sRGB, sized to the text plus padding.
	The image's row 0 is the bottom row, as in every OpenFX image, so the first line of text is
	at the top. A `\n` starts a new line. Lines are left-aligned.

	- macOS: CoreText.
	- Windows: GDI with grayscale antialiasing. The glyph coverage becomes the alpha.
	- Linux: FreeType, with the family and the fallback fonts from fontconfig. Both open at run time.
	  Characters map to glyphs one for one, so ligatures and joined scripts are not shaped.
*/
#pragma once

#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/Types.hpp>

#include <optional>
#include <string>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! How text is drawn. Introduced in OfxGrip 0.5.0. */
struct TextStyle {
	/*! A font family name. A family the system lacks falls back to the system's default. */
	std::string family{"Helvetica"};
	/*! The font size in pixels. */
	double size{24.0};
	/*! The text color, unpremultiplied, read as sRGB. */
	RGBA color{1, 1, 1, 1};
	bool bold{false};
	bool italic{false};
};

/*! The text as an image, or nothing when the text is empty, the size is not positive, or the
    system has no text renderer. Introduced in OfxGrip 0.5.0. */
std::optional<ImageBuffer> textImage(std::string_view utf8, const TextStyle& style = {}, int padding = 4);

/*! Whether this system draws text. Introduced in OfxGrip 0.5.0. */
bool textRenderingAvailable() noexcept;

OFXGRIP_NAMESPACE_END
