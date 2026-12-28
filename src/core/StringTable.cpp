// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/StringTable.hpp>
#include <ofxgrip/core/PathText.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <utility>

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

OFXGRIP_NAMESPACE_BEGIN

// ---- StringTable --------------------------------------------------------------------------------

namespace {

bool readQuoted(std::string_view text, std::size_t& pos, std::string& out)
{
	if (pos >= text.size() || text[pos] != '"') {
		return false;
	}
	++pos;
	out.clear();
	while (pos < text.size()) {
		const char c = text[pos++];
		if (c == '"') {
			return true;
		}
		if (c == '\\' && pos < text.size()) {
			const char e = text[pos++];
			switch (e) {
			case 'n': out.push_back('\n'); break;
			case 't': out.push_back('\t'); break;
			case 'r': out.push_back('\r'); break;
			default: out.push_back(e); break;
			}
			continue;
		}
		out.push_back(c);
	}
	return false;
}

void skipSpaceAndComments(std::string_view text, std::size_t& pos)
{
	for (;;) {
		while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\n' || text[pos] == '\r')) {
			++pos;
		}
		if (text.substr(pos, 2) == "/*") {
			const std::size_t end = text.find("*/", pos + 2);
			pos = end == std::string_view::npos ? text.size() : end + 2;
			continue;
		}
		if (text.substr(pos, 2) == "//") {
			const std::size_t end = text.find('\n', pos);
			pos = end == std::string_view::npos ? text.size() : end + 1;
			continue;
		}
		return;
	}
}

bool readBareKey(std::string_view text, std::size_t& pos, std::string& out)
{
	out.clear();
	while (pos < text.size()) {
		const char c = text[pos];
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
		if (!ok) {
			break;
		}
		out.push_back(c);
		++pos;
	}
	return !out.empty();
}

}  // namespace

Error StringTable::parseStrings(std::string_view text, StringTable& out)
{
	StringTable table;
	std::size_t pos = 0;
	// A UTF-8 byte order mark is skipped.
	if (text.substr(0, 3) == "\xEF\xBB\xBF") {
		pos = 3;
	}
	for (;;) {
		skipSpaceAndComments(text, pos);
		if (pos >= text.size()) {
			break;
		}
		std::string key;
		if (!readQuoted(text, pos, key) && !readBareKey(text, pos, key)) {
			return Error::make(ErrorCode::Codec, "The strings file is unreadable", "expected a key at " + std::to_string(pos));
		}
		skipSpaceAndComments(text, pos);
		if (pos >= text.size() || text[pos] != '=') {
			return Error::make(ErrorCode::Codec, "The strings file is unreadable", "expected '=' at " + std::to_string(pos));
		}
		++pos;
		skipSpaceAndComments(text, pos);
		std::string value;
		if (!readQuoted(text, pos, value)) {
			return Error::make(ErrorCode::Codec, "The strings file is unreadable", "expected a quoted value at " + std::to_string(pos));
		}
		skipSpaceAndComments(text, pos);
		if (pos >= text.size() || text[pos] != ';') {
			return Error::make(ErrorCode::Codec, "The strings file is unreadable", "expected ';' at " + std::to_string(pos));
		}
		++pos;
		table.set(std::move(key), std::move(value));
	}
	out = std::move(table);
	return Error::none();
}

Error StringTable::loadFile(const std::filesystem::path& file, StringTable& out)
{
	std::ifstream in(file, std::ios::binary);
	if (!in) {
		return Error::make(ErrorCode::NotFound, "The strings file cannot be read").with("path", pathText(file));
	}
	std::stringstream buffer;
	buffer << in.rdbuf();
	if (Error e = parseStrings(buffer.str(), out)) {
		return e.with("path", pathText(file));
	}
	return Error::none();
}

void StringTable::set(std::string key, std::string value)
{
	const auto existing = forward_.find(key);
	if (existing != forward_.end()) {
		const std::string old = std::exchange(existing->second, value);
		const auto named = reverse_.find(old);
		if (named != reverse_.end() && named->second == key) {
			// Another key with the same text takes its place.
			const auto other = std::find_if(forward_.begin(), forward_.end(), [&old](const auto& entry) { return entry.second == old; });
			if (other != forward_.end()) {
				named->second = other->first;
			} else {
				reverse_.erase(named);
			}
		}
	} else {
		forward_.emplace(key, value);
	}
	reverse_[std::move(value)] = std::move(key);
}

std::string StringTable::localize(std::string_view key) const
{
	auto it = forward_.find(std::string(key));
	return it == forward_.end() ? std::string(key) : it->second;
}

std::string StringTable::delocalize(std::string_view text) const
{
	auto it = reverse_.find(std::string(text));
	return it == reverse_.end() ? std::string(text) : it->second;
}

// ---- discovery ----------------------------------------------------------------------------------

namespace {

std::atomic<SystemLanguagesProvider>& systemLanguagesOverride() noexcept
{
	static std::atomic<SystemLanguagesProvider> provider{nullptr};
	return provider;
}

/*! The tags of the user's languages, as `fr-CA`. Empty where the environment alone names them. */
std::vector<std::string> systemLanguages()
{
	std::vector<std::string> tags;
#if defined(__APPLE__)
	const CFArrayRef languages = CFLocaleCopyPreferredLanguages();
	if (languages == nullptr) {
		return tags;
	}
	for (CFIndex i = 0; i < CFArrayGetCount(languages); ++i) {
		std::array<char, 64> tag{};
		if (CFStringGetCString(static_cast<CFStringRef>(CFArrayGetValueAtIndex(languages, i)), tag.data(), static_cast<CFIndex>(tag.size()), kCFStringEncodingUTF8)) {
			tags.emplace_back(tag.data());
		}
	}
	CFRelease(languages);
#elif defined(_WIN32)
	ULONG count = 0;
	ULONG length = 0;
	if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &length) == 0) {
		return tags;
	}
	std::vector<wchar_t> names(length);
	if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, names.data(), &length) == 0) {
		return tags;
	}
	// Each name ends in a null, and an empty one ends the list. A tag is ASCII.
	std::string tag;
	for (const wchar_t c : names) {
		if (c != 0) {
			tag.push_back(static_cast<char>(c));
		} else if (!tag.empty()) {
			tags.push_back(std::exchange(tag, {}));
		}
	}
#endif
	return tags;
}

}  // namespace

void setSystemLanguagesProvider(SystemLanguagesProvider provider) noexcept
{
	systemLanguagesOverride().store(provider);
}

std::vector<std::string> preferredLanguages()
{
	std::vector<std::string> out;
	auto add = [&out](const char* value) {
		if (value == nullptr || *value == '\0') {
			return;
		}
		std::string language(value);
		const std::size_t cut = language.find_first_of("_.@");
		if (cut != std::string::npos) {
			language.resize(cut);
		}
		if (!language.empty() && language != "C" && language != "POSIX" && std::find(out.begin(), out.end(), language) == out.end()) {
			out.push_back(language);
		}
	};
	add(std::getenv("OFXGRIP_LANGUAGE"));
	const SystemLanguagesProvider provider = systemLanguagesOverride().load();
	for (std::string tag : provider != nullptr ? provider() : systemLanguages()) {
		while (!tag.empty()) {
			if (std::find(out.begin(), out.end(), tag) == out.end()) {
				out.push_back(tag);
			}
			const std::size_t cut = tag.rfind('-');
			tag.resize(cut == std::string::npos ? 0 : cut);
		}
	}
	add(std::getenv("LC_ALL"));
	add(std::getenv("LC_MESSAGES"));
	add(std::getenv("LANG"));
	if (std::find(out.begin(), out.end(), "en") == out.end()) {
		out.emplace_back("en");
	}
	return out;
}

std::optional<StringTable> findStringTable(const std::filesystem::path& bundlePath, const std::vector<std::string>& languages)
{
	if (bundlePath.empty()) {
		return std::nullopt;
	}
	std::filesystem::path bundle = bundlePath;
	for (std::filesystem::path p = bundlePath; !p.empty(); p = p.parent_path()) {
		if (p.extension() == ".bundle") {
			bundle = p;
			break;
		}
		if (p.parent_path() == p) {
			break;
		}
	}
	const std::filesystem::path resources = bundle / "Contents" / "Resources";
	std::vector<std::filesystem::path> candidates;
	for (const std::string& language : languages) {
		candidates.push_back(resources / (language + ".lproj") / "Localizable.strings");
	}
	candidates.push_back(resources / "Base.lproj" / "Localizable.strings");
	candidates.push_back(resources / "Localizable.strings");
	for (const std::filesystem::path& file : candidates) {
		std::error_code ec;
		if (!std::filesystem::is_regular_file(file, ec)) {
			continue;
		}
		StringTable table;
		if (StringTable::loadFile(file, table).ok()) {
			return table;
		}
	}
	return std::nullopt;
}

OFXGRIP_NAMESPACE_END
