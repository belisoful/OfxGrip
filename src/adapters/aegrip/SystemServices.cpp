// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/SystemServices.hpp>

#include <ofxgrip/ofx/effect/FileLogger.hpp>
#include <ofxgrip/ofx/effect/HostInstance.hpp>

#include <algorithm>
#include <mutex>
#include <vector>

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

OFXGRIP_AEGRIP_NAMESPACE_END
