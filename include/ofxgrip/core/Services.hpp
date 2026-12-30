// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Services.hpp
	@brief The services a tool or an effect needs from whatever runs it: threads, a log, directories,
	       stored blobs, messages, and time.

	The tools take these interfaces and know no host. An adapter implements them, and
	`HostServices` (`HostServices.hpp`) hands them out beside the services that carry the effect
	model. Introduced in OfxGrip 0.5.0 as a header of its own; the interfaces date from 0.1.0.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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

/*! The host callback an effect is inside. Parameter writes are legal only in
    `CreateInstance`, `InstanceChanged`, `SyncPrivateData`, `Interact`, and `EditScope`
    (`ofxParameter.rst` §"Setting Parameters"). */
enum class Phase : std::uint8_t {
	None = 0,
	Load,
	Describe,
	DescribeInContext,
	CreateInstance,
	InstanceChanged,
	SyncPrivateData,
	Interact,
	EditScope,
	ClipPreferences,
	Geometry,        /*!< RoD, RoI, frames needed, identity, time domain. */
	Render,
	Destroy,
	Unload,
};

/*! The name of a phase. */
std::string_view toString(Phase phase) noexcept;
/*! Whether parameter writes are legal in a phase. */
bool phaseAllowsParameterWrites(Phase phase) noexcept;

/*! Keyed blobs that persist with the instance in the host document. The OFX adapter stores
    them in a hidden string parameter and writes them during `SyncPrivateData`. */
class PersistenceService {
public:
	virtual ~PersistenceService() = default;
	virtual Error store(std::string_view key, const Bytes& data) = 0;
	virtual Error load(std::string_view key, Bytes& out) = 0;
	virtual Error remove(std::string_view key) = 0;
	virtual std::vector<std::string> keys() = 0;
	/*! Writes every stored blob to the host. Called on `Flush` and `SyncPrivateData`. */
	virtual Error commit() = 0;
};

/*! The kind of a message. */
enum class MessageKind : std::uint8_t {
	Log = 0,
	Message,
	Warning,
	Error,
	Question,
};

/*! Messages, persistent messages, progress, and the abort check. */
class FeedbackService {
public:
	virtual ~FeedbackService() = default;
	/*! Shows a message. For `Question`, the result is `ErrorCode::None` for yes and `Value` for no. */
	virtual Error message(MessageKind kind, std::string_view id, std::string_view text) = 0;
	/*! Sets the persistent message on the instance where the host supports it. Falls back to a
	    plain message otherwise (Q-RESOLVE-007). */
	virtual Error setPersistentMessage(MessageKind kind, std::string_view id, std::string_view text) = 0;
	virtual Error clearPersistentMessage() = 0;
	/*! Whether the host asked the render to stop. Render loops poll this per band. */
	virtual bool abortRequested() = 0;
	virtual Error progressStart(std::string_view label) = 0;
	/*! Gives a cancellation (`Error::isCancellation`) when the user pressed Cancel. */
	virtual Error progressUpdate(double fraction) = 0;
	virtual Error progressEnd() = 0;
};

/*! The host's time and the project's geometry. */
class TimeService {
public:
	virtual ~TimeService() = default;
	/*! The host's current time. A host that does not tell it, such as Resolve's Edit page, gives the
	    time of the last change of a parameter or a clip, or 0 before the first one. */
	virtual Time currentTime() = 0;
	virtual std::pair<Time, Time> timeBounds() = 0;
	virtual double frameRate() = 0;
	virtual Point2D projectSize() = 0;
	virtual Point2D projectOffset() = 0;
	virtual double projectPixelAspect() = 0;
	/*! The effect's duration in frames. The default is the span of `timeBounds`, counting both
	    ends. Introduced in OfxGrip 0.5.0. */
	virtual Time effectDuration()
	{
		const std::pair<Time, Time> bounds = timeBounds();
		return bounds.second - bounds.first + 1;
	}
	/*! A clip's timing by name. An unknown clip reports `connected` false. The default knows no
	    clip. Introduced in OfxGrip 0.5.0. */
	virtual ClipTiming clipTiming(std::string_view clip)
	{
		ClipTiming timing;
		timing.name = std::string(clip);
		return timing;
	}
	/*! Forgets the full project size the adapter inferred on a host that shrinks the project at
	    a reduced playback resolution (Q-RESOLVE-041), so the next action takes the size the host
	    states as full. Returns false where the adapter infers none. Introduced in OfxGrip
	    0.5.0. */
	virtual bool resetProjectReference() { return false; }
	/*! Moves the host's playhead. `Unsupported` where the host cannot, which the default answers.
	    DaVinci Resolve 21 cannot. Introduced in OfxGrip 0.5.0. */
	virtual Error movePlayhead(Time time) { (void)time; return Error::make(ErrorCode::Unsupported, "This host does not let a plug-in move the playhead"); }
};

OFXGRIP_NAMESPACE_END
