// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/SystemServices.hpp>

#include <ofxgrip/ofx/effect/FileLogger.hpp>
#include <ofxgrip/ofx/effect/HostInstance.hpp>

#include <algorithm>
#include <mutex>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

class NoLog final : public LogService {
public:
	void log(LogLevel, std::string_view) override {}
};

struct OpenLogs {
	std::mutex mutex;
	std::vector<LogService*> logs;
};

OpenLogs& openLogs()
{
	static OpenLogs open;
	return open;
}

}  // namespace

LogService& systemLog() noexcept
{
	static NoLog none;
	OpenLogs& open = openLogs();
	const std::lock_guard lock(open.mutex);
	return open.logs.empty() ? none : *open.logs.back();
}

SystemLogScope::SystemLogScope(LogService& log) : log_(&log)
{
	OpenLogs& open = openLogs();
	const std::lock_guard lock(open.mutex);
	open.logs.push_back(log_);
}

SystemLogScope::~SystemLogScope()
{
	OpenLogs& open = openLogs();
	const std::lock_guard lock(open.mutex);
	const auto mine = std::find(open.logs.begin(), open.logs.end(), log_);
	if (mine != open.logs.end()) {
		open.logs.erase(mine);
	}
}

std::filesystem::path SystemPaths::cacheDirectory()
{
	return defaultCacheDirectory(pluginId_);
}

std::filesystem::path SystemPaths::userSupportDirectory()
{
	return defaultUserSupportDirectory(pluginId_);
}

std::filesystem::path SystemPaths::logDirectory()
{
	return defaultLogDirectory();
}

std::filesystem::path SystemPaths::channelDirectory()
{
	return defaultChannelDirectory();
}

bool SystemPaths::openUrl(std::string_view url)
{
	const auto starts = [url](std::string_view scheme) { return url.substr(0, scheme.size()) == scheme; };
	return (starts("https://") || starts("http://") || starts("mailto:")) && openInBrowser(url);
}

bool SystemPaths::reveal(const std::filesystem::path& path)
{
	return revealInFileBrowser(path);
}

std::filesystem::path pluginFileOf(const void* address)
{
#if defined(_WIN32)
	HMODULE module = nullptr;
	if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(address), &module) == 0) {
		return {};
	}
	std::wstring name(32768, L'\0');
	name.resize(GetModuleFileNameW(module, name.data(), static_cast<DWORD>(name.size())));
	return resourceBundleOf(std::filesystem::path(name));
#else
	Dl_info info{};
	if (dladdr(address, &info) == 0 || info.dli_fname == nullptr) {
		return {};
	}
	return resourceBundleOf(std::filesystem::path(info.dli_fname));
#endif
}

std::filesystem::path resourceBundleOf(const std::filesystem::path& pluginFile)
{
	for (std::filesystem::path folder = pluginFile; folder.has_relative_path(); folder = folder.parent_path()) {
		if (folder.extension() == ".bundle") {
			return folder;
		}
	}
	return pluginFile;
}

OFXGRIP_AEGRIP_NAMESPACE_END
