// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Services.hpp
	@brief The services a tool needs from whatever runs it: threads, a log, and directories.

	The tools take these interfaces and know no host. An adapter implements them, and
	`HostServices` (`HostServices.hpp`) hands them out beside the services that carry the effect
	model. Introduced in OfxGrip 0.5.0 as a header of its own; the interfaces date from 0.1.0.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! Parallel work. The OpenFX adapter uses the host's multithread suite unless the profile says it
    is a stub (Q-RESOLVE-003) or missing (Q-OFX-ANY-013), in which case it runs its own pool. */
class ThreadingService {
public:
	virtual ~ThreadingService() = default;
	virtual unsigned cpuCount() = 0;
	/*! Runs `work(index, count)` for `index` in `[0, count)` across threads and waits for all. */
	virtual Error parallelFor(unsigned count, const std::function<void(unsigned index, unsigned count)>& work) = 0;
	virtual bool isSpawnedThread() = 0;
};

/*! A log line's level. */
enum class LogLevel : std::uint8_t {
	Debug = 0,
	Info,
	Warning,
	Error,
};

/*! Structured logging with a per-host sink. */
class LogService {
public:
	virtual ~LogService() = default;
	virtual void log(LogLevel level, std::string_view message) = 0;
	void debug(std::string_view m) { log(LogLevel::Debug, m); }
	void info(std::string_view m) { log(LogLevel::Info, m); }
	void warning(std::string_view m) { log(LogLevel::Warning, m); }
	void error(std::string_view m) { log(LogLevel::Error, m); }
};

/*! Per-OS directories. */
class PathService {
public:
	virtual ~PathService() = default;
	/*! A machine-local cache directory for this plug-in, created on demand. */
	virtual std::filesystem::path cacheDirectory() = 0;
	/*! The per-user support directory for this plug-in, where user presets live. */
	virtual std::filesystem::path userSupportDirectory() = 0;
	/*! The directory for log files. */
	virtual std::filesystem::path logDirectory() = 0;
	/*! The instance channel's folder, which every OfxGrip plug-in of the user shares. The
	    default is `Channel` beside the plug-in's support folder. Introduced in OfxGrip 0.5.0. */
	virtual std::filesystem::path channelDirectory() { return userSupportDirectory().parent_path() / "Channel"; }
	/*! Opens a URL in the user's browser. The default does nothing and reports false. */
	virtual bool openUrl(std::string_view url)
	{
		(void)url;
		return false;
	}
	/*! Reveals a file or folder in the user's file browser. The default does nothing. */
	virtual bool reveal(const std::filesystem::path& path)
	{
		(void)path;
		return false;
	}
};

OFXGRIP_NAMESPACE_END
