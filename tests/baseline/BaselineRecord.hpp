// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  BaselineRecord.hpp
	@brief The text record of what a test plug-in declares, does, and renders under every host
	       profile, and the comparison with the record checked in under `records/`.

	A record holds one block per host profile, and a block holds titled sections. A section that
	equals the section of the same title in the first profile is written as `= spec`. Pixel rows
	compare within `kPixelTolerance`, because the compilers and the processors round differently.
	Every other line compares exactly.
*/
#pragma once

#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/Value.hpp>
#include <ofxgrip/minihost/MiniHost.hpp>

#include <map>
#include <string>
#include <vector>

namespace ofxgrip::baseline {

/*! The largest difference between two pixel components, in thousandths. */
inline constexpr long kPixelTolerance = 3;

/*! The folder with the records, the saved projects, and the fixture bundle. */
std::string& baselineFolder();
/*! Text on one line: control characters and quotes escaped, UUIDs and the fixture folder masked. */
std::string quotedText(std::string_view text);
/*! The same for bytes, with every byte outside printable ASCII as `\xNN`. */
std::string quotedBytes(const Bytes& bytes);
std::string number(double value);
std::string formatted(const Value& value);
std::string formatted(const RectD& rect);
/*! The blobs of an `ofxgrip_state` text, one line each. */
std::vector<std::string> stateLines(const std::string& text);
/*! Each property with its type, one line each. A pointer shows only whether it is set. */
std::map<std::string, std::string> propertyLines(minihost::PropSet& props);
/*! One line per pixel row, in thousandths, with runs of equal pixels counted. */
std::vector<std::string> pixelLines(const ImageBuffer& image);

class Record {
public:
	void beginProfile(std::string name);
	void section(const std::string& title, std::vector<std::string> lines);
	std::string text() const;

private:
	struct Profile {
		std::string name;
		std::vector<std::pair<std::string, std::vector<std::string>>> sections;
		std::map<std::string, int> titles;
	};
	std::vector<Profile> profiles_;
};

/*! The differences between two records, each with its section, or empty when they match. */
std::vector<std::string> differences(const std::string& expected, const std::string& actual, std::size_t limit = 25);

}  // namespace ofxgrip::baseline
