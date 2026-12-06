// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FolderWatcher.hpp
	@brief Runs a handler when the files in a folder change.

	Introduced in OfxGrip 0.5.0. FxGrip watches a preset folder with `BEPathWatcher`, so a preset
	menu refreshes when a file is added, changed, or removed. OfxGrip asks each operating system:

	- macOS: an FSEvents stream with file events, on a private dispatch queue.
	- Windows: a change notification (`FindFirstChangeNotificationW`) on the watch's own thread.
	- Linux: inotify on the watch's own thread.

	The handler runs on the watch's thread or queue, never on the host's thread. One change can
	run the handler more than once, and changes close together can run it once. A change inside a
	subfolder is not reported. The watch ends when the returned object is destroyed. A handler
	that runs at that moment finishes first, so a handler never destroys its own watch.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <filesystem>
#include <functional>
#include <memory>

OFXGRIP_NAMESPACE_BEGIN

/*! A running watch. Destroying it ends the watch. Introduced in OfxGrip 0.5.0. */
class FolderWatch {
public:
	virtual ~FolderWatch() = default;
	FolderWatch(const FolderWatch&) = delete;
	FolderWatch& operator=(const FolderWatch&) = delete;

	/*! The folder, as the system resolved it. */
	virtual const std::filesystem::path& folder() const noexcept = 0;

protected:
	FolderWatch() = default;
};

/*! Watches a folder. Null when the folder does not exist, is not a folder, or the system cannot
    watch it. Introduced in OfxGrip 0.5.0. */
std::unique_ptr<FolderWatch> watchFolder(const std::filesystem::path& folder, std::function<void()> handler);

OFXGRIP_NAMESPACE_END
