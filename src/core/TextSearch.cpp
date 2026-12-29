// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/TextSearch.hpp>

#include <array>
#include <cstddef>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr char32_t kReplacement = 0xFFFD;

/*! The character at `at`, which moves past it. */
char32_t nextCharacter(std::string_view text, std::size_t& at) noexcept
{
	const auto first = static_cast<unsigned char>(text[at++]);
	if (first < 0x80) {
		return first;
	}
	const int more = first >= 0xF0 && first < 0xF5 ? 3 : first >= 0xE0 && first < 0xF0 ? 2 : first >= 0xC2 && first < 0xE0 ? 1 : 0;
	if (more == 0) {
		return kReplacement;
	}
	char32_t character = first & (0x3Fu >> more);
	for (int i = 0; i < more; ++i) {
		if (at >= text.size() || (static_cast<unsigned char>(text[at]) & 0xC0) != 0x80) {
			return kReplacement;
		}
		character = character << 6 | (static_cast<unsigned char>(text[at++]) & 0x3Fu);
	}
	return character;
}

void appendCharacter(std::string& out, char32_t c)
{
	if (c < 0x80) {
		out += static_cast<char>(c);
	} else if (c < 0x800) {
		out += static_cast<char>(0xC0 | c >> 6);
		out += static_cast<char>(0x80 | (c & 0x3F));
	} else if (c < 0x10000) {
		out += static_cast<char>(0xE0 | c >> 12);
		out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
		out += static_cast<char>(0x80 | (c & 0x3F));
	} else {
		out += static_cast<char>(0xF0 | c >> 18);
		out += static_cast<char>(0x80 | (c >> 12 & 0x3F));
		out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
		out += static_cast<char>(0x80 | (c & 0x3F));
	}
}

// The base letters of a block, with a dot where a letter has none.
constexpr std::string_view kLatin1 = "aaaaaa.ceeeeiiii.nooooo.ouuuuy.." "aaaaaa.ceeeeiiii.nooooo.ouuuuy.y";
constexpr std::string_view kLatinExtendedA = "aaaaaa" "cccccccc" "dddd" "eeeeeeeeee" "gggggggg" "hhhh" "iiiiiiiiii" ".." "jj" "kkk" "llllllllll" "nnnnnnnnn" "oooooo" ".." "rrrrrr"
                                             "ssssssss" "tttttt" "uuuuuuuuuuuu" "ww" "yyy" "zzzzzz" "s";
static_assert(kLatin1.size() == 0x40 && kLatinExtendedA.size() == 0x80);

constexpr std::array<std::pair<char32_t, char32_t>, 28> kAccented{{
	{0x0386, 0x03B1}, {0x0388, 0x03B5}, {0x0389, 0x03B7}, {0x038A, 0x03B9}, {0x038C, 0x03BF}, {0x038E, 0x03C5}, {0x038F, 0x03C9},
	{0x0390, 0x03B9}, {0x03AA, 0x03B9}, {0x03AB, 0x03C5}, {0x03AC, 0x03B1}, {0x03AD, 0x03B5}, {0x03AE, 0x03B7}, {0x03AF, 0x03B9},
	{0x03B0, 0x03C5}, {0x03C2, 0x03C3}, {0x03CA, 0x03B9}, {0x03CB, 0x03C5}, {0x03CC, 0x03BF}, {0x03CD, 0x03C5}, {0x03CE, 0x03C9},
	{0x0439, 0x0438}, {0x0450, 0x0435}, {0x0451, 0x0435}, {0x0453, 0x0433}, {0x0457, 0x0456}, {0x045C, 0x043A}, {0x045E, 0x0443},
}};

char32_t folded(char32_t c) noexcept
{
	if (c < 0x80) {
		return c >= 'A' && c <= 'Z' ? c + 0x20 : c;
	}
	if (c >= 0xC0 && c < 0x100) {
		if (const char base = kLatin1[c - 0xC0]; base != '.') {
			return static_cast<char32_t>(base);
		}
		return c < 0xDF && c != 0xD7 ? c + 0x20 : c;
	}
	if (c >= 0x100 && c < 0x180) {
		const char base = kLatinExtendedA[c - 0x100];
		// A dot marks a letter without a base. Its small form is the odd code point.
		return static_cast<char32_t>(base != '.' ? static_cast<unsigned char>(base) : c | 1U);
	}
	if ((c >= 0x0391 && c <= 0x03A9) || (c >= 0x0410 && c <= 0x042F)) {
		c += 0x20;
	} else if (c >= 0x0400 && c <= 0x040F) {
		c += 0x50;
	}
	for (const auto& [accented, base] : kAccented) {
		if (c == accented) {
			return base;
		}
	}
	return c;
}

std::string_view trimmed(std::string_view text) noexcept
{
	constexpr std::string_view space = " \t\r\n\v\f";
	const std::size_t first = text.find_first_not_of(space);
	return first == std::string_view::npos ? std::string_view() : text.substr(first, text.find_last_not_of(space) - first + 1);
}

}  // namespace

std::string foldedText(std::string_view utf8)
{
	std::string out;
	out.reserve(utf8.size());
	for (std::size_t at = 0; at < utf8.size();) {
		const char32_t character = nextCharacter(utf8, at);
		const bool combining = character >= 0x0300 && character < 0x0370;
		if (!combining) {
			appendCharacter(out, folded(character));
		}
	}
	return out;
}

bool textContains(std::string_view text, std::string_view search)
{
	return foldedText(text).find(foldedText(trimmed(search))) != std::string::npos;
}

OFXGRIP_NAMESPACE_END
