// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/SharedFile.hpp>

#include <ofxgrip/core/PathText.hpp>
#include <ofxgrip/core/Uuid.hpp>

#include <cstring>
#include <fstream>
#include <sstream>
#include <system_error>
#include <vector>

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

#if defined(_WIN32)

namespace {

constexpr int kShareAttempts = 20;

bool isSharingError(DWORD error) noexcept
{
	return error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED;
}

/*! A rename that replaces a target held open with delete sharing. */
bool posixRename(const std::filesystem::path& source, const std::filesystem::path& target)
{
	// FILE_RENAME_INFO with its Flags member, declared here because the SDK declares Flags only
	// for _WIN32_WINNT 0x0A00 and later.
	struct RenameInformation {
		DWORD flags;
		HANDLE rootDirectory;
		DWORD fileNameLength;
		WCHAR fileName[1];
	};
	constexpr DWORD kReplaceIfExists = 0x1;
	constexpr DWORD kPosixSemantics = 0x2;
	constexpr int kFileRenameInfoEx = 22;
	const std::wstring name = target.wstring();
	std::vector<unsigned char> storage(sizeof(RenameInformation) + name.size() * sizeof(WCHAR));
	auto* info = reinterpret_cast<RenameInformation*>(storage.data());
	info->flags = kReplaceIfExists | kPosixSemantics;
	info->rootDirectory = nullptr;
	info->fileNameLength = static_cast<DWORD>(name.size() * sizeof(WCHAR));
	std::memcpy(info->fileName, name.data(), name.size() * sizeof(WCHAR));
	HANDLE handle = CreateFileW(source.c_str(), DELETE | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (handle == INVALID_HANDLE_VALUE) {
		return false;
	}
	const BOOL renamed = SetFileInformationByHandle(handle, static_cast<FILE_INFO_BY_HANDLE_CLASS>(kFileRenameInfoEx), info, static_cast<DWORD>(storage.size()));
	CloseHandle(handle);
	return renamed != 0;
}

}  // namespace

bool readSharedFile(const std::filesystem::path& file, std::string& text)
{
	for (int attempt = 0; attempt < kShareAttempts; ++attempt) {
		HANDLE handle = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (handle == INVALID_HANDLE_VALUE) {
			if (!isSharingError(GetLastError())) {
				return false;
			}
			Sleep(1);
			continue;
		}
		text.clear();
		char buffer[16384];
		DWORD got = 0;
		bool ok = true;
		while ((ok = ReadFile(handle, buffer, sizeof buffer, &got, nullptr) != 0) && got > 0) {
			text.append(buffer, got);
		}
		CloseHandle(handle);
		return ok;
	}
	return false;
}

Error replaceFile(const std::filesystem::path& source, const std::filesystem::path& target)
{
	if (posixRename(source, target)) {
		return Error::none();
	}
	DWORD error = 0;
	for (int attempt = 0; attempt < kShareAttempts; ++attempt) {
		if (MoveFileExW(source.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)) {
			return Error::none();
		}
		error = GetLastError();
		if (!isSharingError(error)) {
			break;
		}
		Sleep(1);
	}
	return Error::make(ErrorCode::Failed, "The file cannot be replaced").with("path", pathText(target)).with("reason", std::system_category().message(static_cast<int>(error)));
}

#else

bool readSharedFile(const std::filesystem::path& file, std::string& text)
{
	std::ifstream in(file, std::ios::binary);
	if (!in) {
		return false;
	}
	std::stringstream buffer;
	buffer << in.rdbuf();
	text = buffer.str();
	return !in.bad();
}

Error replaceFile(const std::filesystem::path& source, const std::filesystem::path& target)
{
	std::error_code ec;
	std::filesystem::rename(source, target, ec);
	if (ec) {
		return Error::make(ErrorCode::Failed, "The file cannot be replaced").with("path", pathText(target)).with("reason", ec.message());
	}
	return Error::none();
}

#endif

Error writeSharedFile(const std::filesystem::path& target, std::span<const std::uint8_t> bytes)
{
	// A short name of its own, so that a long `target` stays within the system's limits.
	const std::filesystem::path temporary = target.parent_path() / ("." + makeUuid().substr(0, 13) + ".tmp");
	std::error_code ignored;
	{
		std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
		out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
		// The last bytes reach the disk with the close, so its result counts.
		out.close();
		if (!out) {
			std::filesystem::remove(temporary, ignored);
			return Error::make(ErrorCode::Failed, "The file cannot be written").with("path", pathText(target));
		}
	}
	if (Error e = replaceFile(temporary, target)) {
		std::filesystem::remove(temporary, ignored);
		return e;
	}
	return Error::none();
}

Error writeSharedFile(const std::filesystem::path& target, std::string_view text)
{
	return writeSharedFile(target, std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
}

std::string safeFileName(std::string_view name)
{
	std::string out;
	for (const char c : name) {
		const bool refused = std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos || static_cast<unsigned char>(c) < 0x20;
		out.push_back(refused ? '_' : c);
	}
	while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
		out.pop_back();
	}
	return out;
}

OFXGRIP_NAMESPACE_END
