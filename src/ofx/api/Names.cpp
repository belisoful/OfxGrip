// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/api/Names.hpp>

OFXGRIP_NAMESPACE_BEGIN

std::string sanitizeLabel(const std::string& text, bool strict)
{
	std::string out;
	out.reserve(text.size());
	for (char ch : text) {
		const unsigned char c = static_cast<unsigned char>(ch);
		if (c == '<' || c == '>' || c == '&') {
			out.push_back(' ');
		} else if (c < 0x20) {
			out.push_back(' ');
		} else if (strict && c >= 0x7F) {
			out.push_back('?');
		} else {
			out.push_back(static_cast<char>(c));
		}
	}
	return out;
}

OFXGRIP_NAMESPACE_END
