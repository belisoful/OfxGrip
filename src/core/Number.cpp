// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Number.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <locale.h>

#if defined(__APPLE__)
#include <xlocale.h>
#endif

OFXGRIP_NAMESPACE_BEGIN

bool parseNumber(std::string_view text, double& out)
{
	// Apple's `from_chars` for a double needs a newer system than OfxGrip does.
	const std::string copy(text);
	if (copy.empty() || copy.front() == ' ' || (copy.front() >= '\t' && copy.front() <= '\r')) {
		return false;
	}
	char* end = nullptr;
#if defined(_WIN32)
	static const _locale_t locale = _create_locale(LC_ALL, "C");
	const double value = _strtod_l(copy.c_str(), &end, locale);
#else
	static const locale_t locale = newlocale(LC_ALL_MASK, "C", nullptr);
	const double value = strtod_l(copy.c_str(), &end, locale);
#endif
	if (end != copy.c_str() + copy.size()) {
		return false;
	}
	out = value;
	return true;
}

std::string fixedNumber(double value, int decimals)
{
	// The largest double has 309 digits before the point.
	std::array<char, 400> text{};
	const auto result = std::to_chars(text.data(), text.data() + text.size(), value, std::chars_format::fixed, std::clamp(decimals, 0, 60));
	return {text.data(), result.ptr};
}

OFXGRIP_NAMESPACE_END
