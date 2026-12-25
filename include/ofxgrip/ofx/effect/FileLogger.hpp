// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FileLogger.hpp
	@brief The log file of a plug-in and the per-OS folders it keeps files in.

	`FileLogger` and the folders were introduced in OfxGrip 0.1.0. The header was introduced in 0.5.0.
*/
#pragma once

#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/core/Types.hpp>

#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! A log that writes to a file under the per-OS log directory and to stderr. Thread-safe. */
class FileLogger final : public LogService {
public:
	explicit FileLogger(std::string name);
	~FileLogger() override;
	void log(LogLevel level, std::string_view message) override;
	void setLevel(LogLevel level) noexcept { level_ = level; }
	LogLevel level() const noexcept { return level_; }
	const std::filesystem::path& path() const noexcept { return path_; }
	/*! Mirrors every line to stderr as well as the file. Off by default. */
	void setEcho(bool on) noexcept { echo_ = on; }

private:
	std::mutex mutex_;
	std::string name_;
	std::filesystem::path path_;
	LogLevel level_{LogLevel::Info};
	bool echo_{false};
	void* file_{nullptr};
};

/*! The per-OS log directory: `~/Library/Logs/OfxGrip` on macOS, `%LOCALAPPDATA%\OfxGrip\Logs`
    on Windows, `$XDG_STATE_HOME/ofxgrip/log` or `~/.local/state/ofxgrip/log` on Linux. The
    `OFXGRIP_LOG_DIR` environment variable, read once at load, overrides it for tests and tools. */
std::filesystem::path defaultLogDirectory();
/*! The per-OS cache directory for a plug-in identifier (`~/Library/Caches/OfxGrip/<id>` on
    macOS). `OFXGRIP_CACHE_DIR` overrides the root for tests and tools. */
std::filesystem::path defaultCacheDirectory(std::string_view pluginId);
/*! The per-OS user support directory for a plug-in identifier, where user presets live
    (`~/Library/Application Support/OfxGrip/<id>` on macOS). `OFXGRIP_SUPPORT_DIR` overrides
    the root. */
std::filesystem::path defaultUserSupportDirectory(std::string_view pluginId);
/*! The instance channel's folder, which every OfxGrip plug-in of the user shares:
    `~/Library/Application Support/OfxGrip/Channel` on macOS, `%LOCALAPPDATA%\OfxGrip\Channel`
    on Windows (machine state, kept out of the roaming profile), and `Channel` beside the
    support folders on Linux. `OFXGRIP_SUPPORT_DIR` overrides the root. Introduced in
    OfxGrip 0.5.0. */
std::filesystem::path defaultChannelDirectory();

OFXGRIP_NAMESPACE_END
