// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "BaselineRecord.hpp"

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/Plist.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <regex>
#include <sstream>

namespace ofxgrip::baseline {

namespace {

constexpr std::string_view kPixelPrefix = "  px ";

std::string masked(std::string text)
{
	const std::string& folder = baselineFolder();
	for (std::size_t at = text.find(folder); at != std::string::npos; at = text.find(folder)) {
		text.replace(at, folder.size(), "<baseline>");
	}
	static const std::regex uuid("[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-4[0-9A-Fa-f]{3}-[89ABab][0-9A-Fa-f]{3}-[0-9A-Fa-f]{12}");
	return std::regex_replace(text, uuid, "<uuid>");
}

std::string escaped(std::string_view text, bool bytes)
{
	std::string out;
	for (const char ch : text) {
		const auto c = static_cast<unsigned char>(ch);
		if (c == '"' || c == '\\') {
			out += '\\';
			out += ch;
		} else if (c == '\n') {
			out += "\\n";
		} else if (c < 0x20 || c == 0x7F || (bytes && c > 0x7F)) {
			char hex[5];
			std::snprintf(hex, sizeof hex, "\\x%02X", static_cast<unsigned>(c));
			out += hex;
		} else {
			out += ch;
		}
	}
	return out;
}

std::vector<std::string> split(const std::string& text)
{
	std::vector<std::string> lines;
	std::istringstream in(text);
	for (std::string line; std::getline(in, line);) {
		if (!line.empty() && line.back() == '\r') {
			line.pop_back();
		}
		lines.push_back(std::move(line));
	}
	return lines;
}

/*! A pixel row's components, with its runs expanded. False when the text is not a row. */
bool readPixels(const std::string& line, std::string& row, std::vector<long>& out)
{
	std::istringstream in(line.substr(kPixelPrefix.size()));
	if (!(in >> row)) {
		return false;
	}
	for (std::string token; in >> token;) {
		const std::size_t star = token.find('*');
		const long count = star == std::string::npos ? 1 : std::strtol(token.c_str() + star + 1, nullptr, 10);
		std::vector<long> pixel;
		std::istringstream parts(token.substr(0, star));
		for (std::string part; std::getline(parts, part, ',');) {
			char* end = nullptr;
			pixel.push_back(std::strtol(part.c_str(), &end, 10));
			if (end == part.c_str()) {
				return false;
			}
		}
		for (long i = 0; i < count; ++i) {
			out.insert(out.end(), pixel.begin(), pixel.end());
		}
	}
	return true;
}

bool sameLine(const std::string& a, const std::string& b)
{
	if (a == b) {
		return true;
	}
	if (a.compare(0, kPixelPrefix.size(), kPixelPrefix) != 0 || b.compare(0, kPixelPrefix.size(), kPixelPrefix) != 0) {
		return false;
	}
	std::string rowA;
	std::string rowB;
	std::vector<long> pixelsA;
	std::vector<long> pixelsB;
	if (!readPixels(a, rowA, pixelsA) || !readPixels(b, rowB, pixelsB) || rowA != rowB || pixelsA.size() != pixelsB.size()) {
		return false;
	}
	return std::equal(pixelsA.begin(), pixelsA.end(), pixelsB.begin(), [](long x, long y) { return std::labs(x - y) <= kPixelTolerance; });
}

}  // namespace

std::string& baselineFolder()
{
	static std::string folder(OFXGRIP_BASELINE_DIR);
	return folder;
}

std::string quotedText(std::string_view text)
{
	return "\"" + escaped(masked(std::string(text)), false) + "\"";
}

std::string quotedBytes(const Bytes& bytes)
{
	return "\"" + escaped(masked(std::string(bytes.begin(), bytes.end())), true) + "\"";
}

std::string number(double value)
{
	char text[40];
	std::snprintf(text, sizeof text, "%.6g", value == 0.0 ? 0.0 : value);
	return text;
}

std::string formatted(const RectD& rect)
{
	return "[" + number(rect.x1) + " " + number(rect.y1) + " " + number(rect.x2) + " " + number(rect.y2) + "]";
}

std::string formatted(const Value& value)
{
	switch (value.kind()) {
	case ValueKind::Empty: return "empty";
	case ValueKind::Bool: return value.as<bool>() ? "true" : "false";
	case ValueKind::Int: return "int " + std::to_string(value.as<int>());
	case ValueKind::Double: return number(value.as<double>());
	case ValueKind::Point2D: return "(" + number(value.as<Point2D>().x) + " " + number(value.as<Point2D>().y) + ")";
	case ValueKind::Point3D: return "(" + number(value.as<Point3D>().x) + " " + number(value.as<Point3D>().y) + " " + number(value.as<Point3D>().z) + ")";
	case ValueKind::RGB: return "rgb(" + number(value.as<RGB>().r) + " " + number(value.as<RGB>().g) + " " + number(value.as<RGB>().b) + ")";
	case ValueKind::RGBA: {
		const RGBA& c = value.as<RGBA>();
		return "rgba(" + number(c.r) + " " + number(c.g) + " " + number(c.b) + " " + number(c.a) + ")";
	}
	case ValueKind::String: return quotedText(value.as<std::string>());
	case ValueKind::Blob: return "bytes " + quotedBytes(value.as<Bytes>());
	}
	return "?";
}

std::vector<std::string> stateLines(const std::string& text)
{
	if (text.empty()) {
		return {"empty"};
	}
	const std::size_t colon = text.find(':');
	Bytes raw;
	if (colon == std::string::npos || !base64Decode(std::string_view(text).substr(colon + 1), raw)) {
		return {"unreadable " + quotedText(text)};
	}
	std::vector<std::string> lines{"prefix " + text.substr(0, colon + 1)};
	ByteReader reader(raw);
	std::uint16_t keyLength = 0;
	while (reader.u16(keyLength)) {
		std::string key;
		Bytes data;
		for (std::uint16_t i = 0; i < keyLength; ++i) {
			std::uint8_t c = 0;
			if (!reader.u8(c)) {
				lines.emplace_back("truncated");
				return lines;
			}
			key.push_back(static_cast<char>(c));
		}
		if (!reader.bytes(data)) {
			lines.emplace_back("truncated");
			return lines;
		}
		lines.push_back("blob " + key + " (" + std::to_string(data.size()) + " bytes) " + quotedBytes(data));
	}
	return lines;
}

std::map<std::string, std::string> propertyLines(minihost::PropSet& props)
{
	std::map<std::string, std::string> out;
	const OfxPropertySuiteV1* suite = minihost::PropSet::suite();
	for (const std::string& name : props.names()) {
		std::string text;
		const int dimension = props.dimension(name);
		for (int i = 0; i < dimension; ++i) {
			text += i == 0 ? "" : " ";
			int integer = 0;
			double real = 0;
			char* string = nullptr;
			void* pointer = nullptr;
			if (suite->propGetInt(props.handle(), name.c_str(), i, &integer) == kOfxStatOK) {
				text += "int:" + std::to_string(integer);
			} else if (suite->propGetDouble(props.handle(), name.c_str(), i, &real) == kOfxStatOK) {
				text += "double:" + number(real);
			} else if (suite->propGetString(props.handle(), name.c_str(), i, &string) == kOfxStatOK) {
				text += quotedText(string != nullptr ? string : "");
			} else if (suite->propGetPointer(props.handle(), name.c_str(), i, &pointer) == kOfxStatOK) {
				text += pointer != nullptr ? "pointer:set" : "pointer:null";
			} else {
				text += "unreadable";
			}
		}
		out[name] = text;
	}
	return out;
}

std::vector<std::string> pixelLines(const ImageBuffer& image)
{
	std::vector<std::string> lines;
	const ImageView view = image.view();
	const RectI bounds = view.desc.bounds;
	lines.push_back(std::string("frame ") + std::string(toString(view.desc.depth)) + " " + std::string(toString(view.desc.components)) + " [" + std::to_string(bounds.x1) + " " + std::to_string(bounds.y1) + " " + std::to_string(bounds.x2) + " " + std::to_string(bounds.y2) + "]");
	const std::size_t components = componentCount(view.desc.components);
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		std::string line = std::string(kPixelPrefix.substr(2)) + "y" + std::to_string(y);
		std::string previous;
		int run = 0;
		const auto finish = [&]() {
			if (run > 0) {
				line += " " + previous + (run > 1 ? "*" + std::to_string(run) : "");
			}
		};
		for (int x = bounds.x1; x < bounds.x2; ++x) {
			std::string pixel;
			for (std::size_t c = 0; c < components; ++c) {
				const float value = readComponent(view.pixel(x, y), view.desc.depth, c);
				pixel += (c == 0 ? "" : ",") + (std::isfinite(value) ? std::to_string(std::lround(value * 1000.0f)) : std::string("nan"));
			}
			if (pixel == previous) {
				++run;
				continue;
			}
			finish();
			previous = pixel;
			run = 1;
		}
		finish();
		lines.push_back(std::move(line));
	}
	return lines;
}

void Record::beginProfile(std::string name)
{
	profiles_.push_back({std::move(name), {}, {}});
}

void Record::section(const std::string& title, std::vector<std::string> lines)
{
	Profile& profile = profiles_.back();
	const int uses = ++profile.titles[title];
	profile.sections.emplace_back(uses == 1 ? title : title + " (" + std::to_string(uses) + ")", std::move(lines));
}

std::string Record::text() const
{
	std::string out;
	std::map<std::string, const std::vector<std::string>*> first;
	for (const Profile& profile : profiles_) {
		out += "@@ profile " + profile.name + "\n";
		const bool isFirst = &profile == &profiles_.front();
		for (const auto& [title, lines] : profile.sections) {
			const auto same = first.find(title);
			if (!isFirst && same != first.end() && *same->second == lines) {
				out += "# " + title + " = " + profiles_.front().name + "\n";
				continue;
			}
			out += "# " + title + "\n";
			for (const std::string& line : lines) {
				out += "  " + line + "\n";
			}
			if (isFirst) {
				first[title] = &lines;
			}
		}
	}
	return out;
}

std::vector<std::string> differences(const std::string& expected, const std::string& actual, std::size_t limit)
{
	const std::vector<std::string> before = split(expected);
	const std::vector<std::string> after = split(actual);
	std::vector<std::string> out;
	std::string profile;
	std::string section;
	std::size_t i = 0;
	std::size_t j = 0;
	while ((i < before.size() || j < after.size()) && out.size() < limit) {
		if (i < before.size() && j < after.size() && sameLine(before[i], after[j])) {
			if (before[i].rfind("@@", 0) == 0) {
				profile = before[i];
			} else if (before[i].rfind("# ", 0) == 0) {
				section = before[i];
			}
			++i;
			++j;
			continue;
		}
		// Step to the nearest line both records hold, so one added line reports one difference.
		std::size_t skipBefore = before.size() - i;
		std::size_t skipAfter = after.size() - j;
		bool found = false;
		for (std::size_t distance = 1; distance <= 200 && !found; ++distance) {
			for (std::size_t a = 0; a <= distance && !found; ++a) {
				const std::size_t b = distance - a;
				if (i + a < before.size() && j + b < after.size() && sameLine(before[i + a], after[j + b])) {
					skipBefore = a;
					skipAfter = b;
					found = true;
				}
			}
		}
		const std::string where = profile + " " + section + ": ";
		for (std::size_t n = 0; n < skipBefore && out.size() < limit; ++n) {
			out.push_back(where + "- " + before[i + n]);
		}
		for (std::size_t n = 0; n < skipAfter && out.size() < limit; ++n) {
			out.push_back(where + "+ " + after[j + n]);
		}
		i += skipBefore;
		j += skipAfter;
	}
	return out;
}

}  // namespace ofxgrip::baseline
