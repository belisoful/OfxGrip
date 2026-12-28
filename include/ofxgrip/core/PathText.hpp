// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  PathText.hpp
	@brief Paths from UTF-8 text and back.

	Introduced in OfxGrip 0.5.0. On Windows a path converts to and from a `std::string` in the
	system's code page. A character that the page lacks then changes, or `string()` throws. OfxGrip's
	text is UTF-8 on every system.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <filesystem>
#include <string>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! A path as UTF-8 text, for a message or to compare a name. It does not throw for any path: half of
    a character that Windows allows in a name reads as U+FFFD. Introduced in OfxGrip 0.5.0. */
std::string pathText(const std::filesystem::path& path);

/*! The path that UTF-8 text names. Introduced in OfxGrip 0.5.0. */
std::filesystem::path pathFromText(std::string_view text);

OFXGRIP_NAMESPACE_END
