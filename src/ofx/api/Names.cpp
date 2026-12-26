// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/api/Names.hpp>

OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! The length of the well-formed UTF-8 character at a place, or 0. */
std::size_t characterLength(std::string_view text, std::size_t at) noexcept
{
	const auto byte = [&](std::size_t i) { return static_cast<unsigned>(static_cast<unsigned char>(text[at + i])); };
	const unsigned first = byte(0);
	const std::size_t length = first < 0x80 ? 1 : first >= 0xC2 && first < 0xE0 ? 2 : first >= 0xE0 && first < 0xF0 ? 3 : first >= 0xF0 && first < 0xF5 ? 4 : 0;
	if (length == 0 || text.size() - at < length) {
		return 0;
	}
	for (std::size_t i = 1; i < length; ++i) {
		if ((byte(i) & 0xC0) != 0x80) {
			return 0;
		}
	}
	// Overlong forms, surrogates, and values past U+10FFFF.
	if ((first == 0xE0 && byte(1) < 0xA0) || (first == 0xED && byte(1) > 0x9F) || (first == 0xF0 && byte(1) < 0x90) || (first == 0xF4 && byte(1) > 0x8F)) {
		return 0;
	}
	return length;
}

}  // namespace

std::string sanitizeLabel(const std::string& text, bool strict)
{
	std::string out;
	out.reserve(text.size());
	for (std::size_t i = 0; i < text.size(); ++i) {
		const unsigned char c = static_cast<unsigned char>(text[i]);
		if (c == '<' || c == '>' || c == '&') {
			out.push_back(' ');
		} else if (c < 0x20) {
			out.push_back(' ');
		} else if (strict && c >= 0x7F) {
			const std::size_t length = c == 0x7F ? 0 : characterLength(text, i);
			if (length == 0) {
				out.push_back('?');
				continue;
			}
			out.append(text, i, length);
			i += length - 1;
		} else {
			out.push_back(static_cast<char>(c));
		}
	}
	return out;
}

OFXGRIP_NAMESPACE_END
