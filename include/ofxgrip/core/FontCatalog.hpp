// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FontCatalog.hpp
	@brief The font families installed on the system, for the FontMenu parameter.

	Introduced in OfxGrip 0.5.0. FxGrip's `FontMenu` lists the fonts AppKit knows. OfxGrip asks
	each operating system:

	- macOS: CoreText's available family names.
	- Windows: GDI's font family enumeration. Vertical-writing duplicates (`@` names) are left out.
	- Linux: fontconfig, opened at run time. Without fontconfig the list is empty.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The installed font family names, sorted and unique. Empty when the system lists none. */
std::vector<std::string> systemFontFamilies();

/*! Sorts the names case-insensitively, then drops empty names and repeats. */
std::vector<std::string> normalizedFontFamilies(std::vector<std::string> names);

/*! A replacement for the operating system's list, or null to restore it. For tests. */
using FontCatalogProvider = std::vector<std::string> (*)();
void setFontCatalogProvider(FontCatalogProvider provider) noexcept;

OFXGRIP_NAMESPACE_END
