// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  StringTable.hpp
	@brief A table of keys and display strings, read from the `.strings` files of a bundle.

	Introduced in OfxGrip 0.5.0. The table was a part of `I18n.hpp` since 0.3.0. The files are Apple
	`.strings` (`"key" = "value";`), shared with FxGrip's bundles, under
	`Contents/Resources/<language>.lproj/Localizable.strings`.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! A key → display string table with its inverse. */
class StringTable {
public:
	/*! Parses `.strings` text: `"key" = "value";` lines, block and line comments, and the
	    backslash escapes for quotes, backslashes, newlines, and tabs. Later entries replace
	    earlier ones. */
	static Error parseStrings(std::string_view text, StringTable& out);
	/*! Reads a `.strings` file. */
	static Error loadFile(const std::filesystem::path& file, StringTable& out);

	void set(std::string key, std::string value);
	bool has(std::string_view key) const noexcept { return forward_.count(std::string(key)) != 0; }
	std::size_t size() const noexcept { return forward_.size(); }
	bool empty() const noexcept { return forward_.empty(); }
	/*! The display string for a key, or the key when the table has none. */
	std::string localize(std::string_view key) const;
	/*! The key for a display string, or the string when the table has none. */
	std::string delocalize(std::string_view text) const;
	const std::map<std::string, std::string>& entries() const noexcept { return forward_; }

private:
	std::map<std::string, std::string> forward_;
	std::map<std::string, std::string> reverse_;
};

/*! The languages to try, most preferred first. Read once at load.

    - `OFXGRIP_LANGUAGE`.
    - The languages of the user's system settings, on macOS and Windows. A host opened from the desktop
      has no language in its environment there. `zh-Hans-CN` stands for `zh-Hans-CN`, `zh-Hans`, and
      `zh`. Introduced in OfxGrip 0.5.0.
    - The language part of `LC_ALL`, `LC_MESSAGES`, or `LANG`.
    - `en`. */
std::vector<std::string> preferredLanguages();
/*! Replaces the system's languages, for a test. Null restores them. Introduced in OfxGrip 0.5.0. */
using SystemLanguagesProvider = std::vector<std::string> (*)();
void setSystemLanguagesProvider(SystemLanguagesProvider provider) noexcept;
/*! The first table found under a bundle for the languages, then `Base.lproj`, then a bare
    `Localizable.strings` in `Contents/Resources`. None when the bundle has no table. */
std::optional<StringTable> findStringTable(const std::filesystem::path& bundlePath, const std::vector<std::string>& languages);

OFXGRIP_NAMESPACE_END
