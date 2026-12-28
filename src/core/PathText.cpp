// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/PathText.hpp>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

OFXGRIP_NAMESPACE_BEGIN

std::string pathText(const std::filesystem::path& path)
{
#if defined(_WIN32)
	const std::wstring& wide = path.native();
	const int units = static_cast<int>(wide.size());
	// Without a flag, a lone surrogate becomes U+FFFD in place of an error. `u8string()` throws.
	const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), units, nullptr, 0, nullptr, nullptr);
	std::string text(static_cast<std::size_t>(size), '\0');
	WideCharToMultiByte(CP_UTF8, 0, wide.data(), units, text.data(), size, nullptr, nullptr);
	return text;
#else
	return path.native();
#endif
}

std::filesystem::path pathFromText(std::string_view text)
{
	return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

OFXGRIP_NAMESPACE_END
