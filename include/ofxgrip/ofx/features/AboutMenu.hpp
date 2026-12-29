// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  AboutMenu.hpp
	@brief The rows of an About menu.

	Introduced in OfxGrip 0.5.0 as a header of its own; the records date from 0.3.0.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <cstdint>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! One row of the About menu. */
struct AboutEntry {
	enum class Kind : std::uint8_t { Link = 0, Separator, Text, Dialog };
	Kind kind{Kind::Link};
	std::string label{};
	std::string url{};                     /*!< The link to open. */
	std::vector<std::string> fallbacks{};  /*!< Further links tried when the first fails. */
	std::string dialogText{};              /*!< The message a dialog row shows. */
	bool operator==(const AboutEntry&) const = default;
};

/*! The About menu an effect presents as a choice parameter. Empty entries mean no menu. */
struct AboutMenu {
	std::string name{"About"};
	std::string mainText{};                /*!< A non-actionable first row. */
	std::vector<AboutEntry> entries{};
	bool empty() const noexcept { return entries.empty() && mainText.empty(); }
	bool operator==(const AboutMenu&) const = default;
};

OFXGRIP_NAMESPACE_END
