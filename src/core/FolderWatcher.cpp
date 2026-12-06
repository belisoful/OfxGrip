// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/FolderWatcher.hpp>

#include <system_error>
#include <utility>

#if defined(__APPLE__)
#include <CoreServices/CoreServices.h>
#include <dispatch/dispatch.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <thread>
#elif defined(__linux__)
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <unistd.h>

#include <cstdint>
#include <thread>
#endif

OFXGRIP_NAMESPACE_BEGIN

namespace {

std::filesystem::path resolvedFolder(const std::filesystem::path& folder)
{
	std::error_code ec;
	if (folder.empty() || !std::filesystem::is_directory(folder, ec)) {
		return {};
	}
	std::filesystem::path resolved = std::filesystem::canonical(folder, ec);
	return ec ? std::filesystem::path() : resolved;
}

#if defined(__APPLE__)

class AppleFolderWatch final : public FolderWatch {
public:
	AppleFolderWatch(std::filesystem::path folder, std::function<void()> handler) : folder_(std::move(folder)), handler_(std::move(handler)) {}

	~AppleFolderWatch() override
	{
		if (stream_ != nullptr) {
			FSEventStreamStop(stream_);
			FSEventStreamInvalidate(stream_);
			FSEventStreamRelease(stream_);
		}
		if (queue_ != nullptr) {
			// A callback already on the queue finishes before the watch's members go.
			dispatch_sync_f(queue_, nullptr, [](void*) {});
			dispatch_release(queue_);
		}
	}

	const std::filesystem::path& folder() const noexcept override { return folder_; }

	bool start()
	{
		const std::string path = folder_.string();
		CFStringRef cfPath = CFStringCreateWithCString(kCFAllocatorDefault, path.c_str(), kCFStringEncodingUTF8);
		if (cfPath == nullptr) {
			return false;
		}
		const void* values[] = {cfPath};
		CFArrayRef paths = CFArrayCreate(kCFAllocatorDefault, values, 1, &kCFTypeArrayCallBacks);
		CFRelease(cfPath);
		if (paths == nullptr) {
			return false;
		}
		FSEventStreamContext context{};
		context.info = this;
		stream_ = FSEventStreamCreate(kCFAllocatorDefault, &AppleFolderWatch::callback, &context, paths, kFSEventStreamEventIdSinceNow, 0.05, kFSEventStreamCreateFlagFileEvents | kFSEventStreamCreateFlagNoDefer);
		CFRelease(paths);
		if (stream_ == nullptr) {
			return false;
		}
		queue_ = dispatch_queue_create("com.belisoful.ofxgrip.folderwatch", DISPATCH_QUEUE_SERIAL);
		FSEventStreamSetDispatchQueue(stream_, queue_);
		return FSEventStreamStart(stream_);
	}

private:
	static void callback(ConstFSEventStreamRef, void* info, size_t count, void* eventPaths, const FSEventStreamEventFlags*, const FSEventStreamEventId*)
	{
		auto* self = static_cast<AppleFolderWatch*>(info);
		const auto* const* paths = static_cast<const char* const*>(eventPaths);
		bool direct = false;
		for (size_t i = 0; i < count && !direct; ++i) {
			const std::filesystem::path changed(paths[i]);
			direct = changed == self->folder_ || changed.parent_path() == self->folder_;
		}
		if (direct) {
			self->handler_();
		}
	}

	std::filesystem::path folder_;
	std::function<void()> handler_;
	FSEventStreamRef stream_{nullptr};
	dispatch_queue_t queue_{nullptr};
};

#elif defined(_WIN32)

class WindowsFolderWatch final : public FolderWatch {
public:
	WindowsFolderWatch(std::filesystem::path folder, std::function<void()> handler) : folder_(std::move(folder)), handler_(std::move(handler)) {}

	~WindowsFolderWatch() override
	{
		if (stop_ != nullptr) {
			SetEvent(stop_);
		}
		if (thread_.joinable()) {
			thread_.join();
		}
		if (change_ != INVALID_HANDLE_VALUE) {
			FindCloseChangeNotification(change_);
		}
		if (stop_ != nullptr) {
			CloseHandle(stop_);
		}
	}

	const std::filesystem::path& folder() const noexcept override { return folder_; }

	bool start()
	{
		change_ = FindFirstChangeNotificationW(folder_.c_str(), FALSE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE);
		if (change_ == INVALID_HANDLE_VALUE) {
			return false;
		}
		stop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		if (stop_ == nullptr) {
			return false;
		}
		thread_ = std::thread([this]() { run(); });
		return true;
	}

private:
	void run()
	{
		const HANDLE handles[2] = {stop_, change_};
		for (;;) {
			const DWORD woken = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
			if (woken != WAIT_OBJECT_0 + 1) {
				return;
			}
			handler_();
			if (!FindNextChangeNotification(change_)) {
				return;
			}
		}
	}

	std::filesystem::path folder_;
	std::function<void()> handler_;
	HANDLE change_{INVALID_HANDLE_VALUE};
	HANDLE stop_{nullptr};
	std::thread thread_;
};

#elif defined(__linux__)

class LinuxFolderWatch final : public FolderWatch {
public:
	LinuxFolderWatch(std::filesystem::path folder, std::function<void()> handler) : folder_(std::move(folder)), handler_(std::move(handler)) {}

	~LinuxFolderWatch() override
	{
		if (stop_ >= 0) {
			const std::uint64_t one = 1;
			[[maybe_unused]] const ssize_t written = ::write(stop_, &one, sizeof one);
		}
		if (thread_.joinable()) {
			thread_.join();
		}
		if (inotify_ >= 0) {
			::close(inotify_);
		}
		if (stop_ >= 0) {
			::close(stop_);
		}
	}

	const std::filesystem::path& folder() const noexcept override { return folder_; }

	bool start()
	{
		inotify_ = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
		if (inotify_ < 0) {
			return false;
		}
		constexpr std::uint32_t kMask = IN_CREATE | IN_DELETE | IN_MODIFY | IN_CLOSE_WRITE | IN_MOVED_FROM | IN_MOVED_TO | IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF;
		if (inotify_add_watch(inotify_, folder_.c_str(), kMask) < 0) {
			return false;
		}
		stop_ = eventfd(0, EFD_CLOEXEC);
		if (stop_ < 0) {
			return false;
		}
		thread_ = std::thread([this]() { run(); });
		return true;
	}

private:
	void run()
	{
		alignas(inotify_event) char buffer[4096];
		for (;;) {
			pollfd fds[2] = {{stop_, POLLIN, 0}, {inotify_, POLLIN, 0}};
			if (::poll(fds, 2, -1) < 0) {
				return;
			}
			if ((fds[0].revents & POLLIN) != 0) {
				return;
			}
			bool changed = false;
			bool gone = false;
			for (;;) {
				const ssize_t length = ::read(inotify_, buffer, sizeof buffer);
				if (length <= 0) {
					break;
				}
				for (ssize_t offset = 0; offset < length;) {
					const auto* event = reinterpret_cast<const inotify_event*>(buffer + offset);
					changed = true;
					gone = gone || (event->mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_IGNORED)) != 0;
					offset += static_cast<ssize_t>(sizeof(inotify_event) + event->len);
				}
			}
			if (changed) {
				handler_();
			}
			if (gone) {
				return;
			}
		}
	}

	std::filesystem::path folder_;
	std::function<void()> handler_;
	int inotify_{-1};
	int stop_{-1};
	std::thread thread_;
};

#endif

}  // namespace

std::unique_ptr<FolderWatch> watchFolder(const std::filesystem::path& folder, std::function<void()> handler)
{
	std::filesystem::path resolved = resolvedFolder(folder);
	if (resolved.empty() || !handler) {
		return nullptr;
	}
#if defined(__APPLE__)
	auto watch = std::make_unique<AppleFolderWatch>(std::move(resolved), std::move(handler));
#elif defined(_WIN32)
	auto watch = std::make_unique<WindowsFolderWatch>(std::move(resolved), std::move(handler));
#elif defined(__linux__)
	auto watch = std::make_unique<LinuxFolderWatch>(std::move(resolved), std::move(handler));
#else
	return nullptr;
#endif
#if defined(__APPLE__) || defined(_WIN32) || defined(__linux__)
	if (!watch->start()) {
		return nullptr;
	}
	return watch;
#endif
}

OFXGRIP_NAMESPACE_END
