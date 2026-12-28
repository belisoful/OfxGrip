// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SharedFile.hpp
	@brief Files that several processes read and replace: a read that lets a writer replace the
	       file, a write that finishes or changes nothing, and a replace that succeeds while a
	       reader holds the old file open.

	Introduced in OfxGrip 0.5.0. On macOS and Linux a rename replaces an open file, and these
	functions are a plain read and `std::filesystem::rename`. On Windows a file a reader holds
	open blocks a rename unless the reader shares delete access. `readSharedFile` shares it, and
	`replaceFile` uses a POSIX-semantics rename (Windows 10 1709 and later, NTFS) with a retried
	`MoveFileExW` as the fallback. A reader in another program should open these files with
	delete sharing; one that does not delays a replace by up to about 20 ms.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! Reads a whole file into `text`. Returns false when the file is missing or unreadable. */
bool readSharedFile(const std::filesystem::path& file, std::string& text);

/*! Moves `source` over `target` in one step, replacing a `target` another process holds open.
    On failure `source` stays in place and the error carries the reason. */
Error replaceFile(const std::filesystem::path& source, const std::filesystem::path& target);

/*! Writes a whole file. The bytes go to a new file beside `target`, which then takes its place, so a
    reader sees the old content or the new one. A write that does not finish, as on a full disk,
    leaves `target` as it was and returns an error. Introduced in OfxGrip 0.5.0. */
Error writeSharedFile(const std::filesystem::path& target, std::span<const std::uint8_t> bytes);
/*! The same for text. Introduced in OfxGrip 0.5.0. */
Error writeSharedFile(const std::filesystem::path& target, std::string_view text);

/*! A name with the characters a file system refuses replaced by `_`, and without trailing dots and
    spaces. */
std::string safeFileName(std::string_view name);

OFXGRIP_NAMESPACE_END
