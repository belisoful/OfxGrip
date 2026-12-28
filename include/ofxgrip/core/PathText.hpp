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

/*! The path that UTF-8 text names. It does not throw for text that is not UTF-8: on Windows, the
    wrong bytes read as U+FFFD. Introduced in OfxGrip 0.5.0. */
std::filesystem::path pathFromText(std::string_view text);

/*! The path that a host's text names. OpenFX states no encoding for the path of a bundle, and a Windows
    host may send UTF-8 or text in the system's code page: text that is not UTF-8 is read in the code
    page. On the other systems it is `pathFromText`. Introduced in OfxGrip 0.5.0. */
std::filesystem::path pathFromHostText(std::string_view text);

/*! The path that an environment variable holds, or an empty path without one. On Windows the variable
    is read as wide text, so a user name outside the code page keeps its characters. Introduced in
    OfxGrip 0.5.0. */
std::filesystem::path environmentPath(const char* name);

OFXGRIP_NAMESPACE_END
