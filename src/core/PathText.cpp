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
#else
#include <cstdlib>
#endif

OFXGRIP_NAMESPACE_BEGIN

#if defined(_WIN32)
namespace {

std::wstring wideText(std::string_view text, UINT codePage, DWORD flags)
{
	const int bytes = static_cast<int>(text.size());
	const int size = MultiByteToWideChar(codePage, flags, text.data(), bytes, nullptr, 0);
	std::wstring wide(static_cast<std::size_t>(size), L'\0');
	MultiByteToWideChar(codePage, flags, text.data(), bytes, wide.data(), size);
	return wide;
}

}  // namespace
#endif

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
#if defined(_WIN32)
	// Without a flag, bytes that are not UTF-8 become U+FFFD. A path made from a `u8string` throws.
	return std::filesystem::path(wideText(text, CP_UTF8, 0));
#else
	return std::filesystem::path(text);
#endif
}

std::filesystem::path pathFromHostText(std::string_view text)
{
#if defined(_WIN32)
	std::wstring wide = wideText(text, CP_UTF8, MB_ERR_INVALID_CHARS);
	if (wide.empty()) {
		wide = wideText(text, CP_ACP, 0);
	}
	return std::filesystem::path(std::move(wide));
#else
	return pathFromText(text);
#endif
}

std::filesystem::path environmentPath(const char* name)
{
#if defined(_WIN32)
	const std::filesystem::path wideName = pathFromText(name);
	std::wstring value;
	// The size grows when another thread sets a longer value between the two calls.
	for (DWORD size = GetEnvironmentVariableW(wideName.c_str(), nullptr, 0); size > value.size();) {
		value.resize(size);
		size = GetEnvironmentVariableW(wideName.c_str(), value.data(), size);
		if (size < value.size()) {
			value.resize(size);
			return std::filesystem::path(std::move(value));
		}
	}
	return {};
#else
	const char* value = std::getenv(name);
	return value == nullptr ? std::filesystem::path() : std::filesystem::path(value);
#endif
}

OFXGRIP_NAMESPACE_END
