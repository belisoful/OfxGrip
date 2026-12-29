// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  TextSearch.hpp
	@brief Finding a text in another one without regard to case and accents.

	Introduced in OfxGrip 0.5.0. The folding covers the Latin, Greek, and Cyrillic letters up to U+045F
	and drops combining accents, so a file name that macOS decomposed matches too. Every other
	character matches itself.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <string>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! A UTF-8 text in lower case without accents. Bytes that are not UTF-8 read as U+FFFD. Introduced in
    OfxGrip 0.5.0. */
std::string foldedText(std::string_view utf8);

/*! Whether `text` contains `search`, without regard to case and accents. White space around `search` does
    not count, and an empty search is in every text. Introduced in OfxGrip 0.5.0. */
bool textContains(std::string_view text, std::string_view search);

OFXGRIP_NAMESPACE_END
