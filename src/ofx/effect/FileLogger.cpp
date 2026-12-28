// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/FileLogger.hpp>

#include <ofxgrip/core/PathText.hpp>

#include <cstdio>
#include <cstdlib>
#include <ctime>

OFXGRIP_NAMESPACE_BEGIN

// ---- directories --------------------------------------------------------------------------------

namespace {

std::filesystem::path homeDirectory()
{
#if defined(_WIN32)
	if (const std::filesystem::path profile = environmentPath("USERPROFILE"); !profile.empty()) {
		return profile;
	}
#else
	if (const std::filesystem::path home = environmentPath("HOME"); !home.empty()) {
		return home;
	}
#endif
	return std::filesystem::temp_directory_path();
}

std::filesystem::path ensure(const std::filesystem::path& dir)
{
	std::error_code ec;
	std::filesystem::create_directories(dir, ec);
	return dir;
}

std::string safeName(std::string_view id)
{
	std::string out;
	for (char c : id) {
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
		out.push_back(ok ? c : '_');
	}
	return out.empty() ? std::string("plugin") : out;
}

}  // namespace

std::filesystem::path defaultLogDirectory()
{
	// Read once at load, never at render time: an override for tests and tooling.
	if (const std::filesystem::path override = environmentPath("OFXGRIP_LOG_DIR"); !override.empty()) {
		return ensure(override);
	}
#if defined(__APPLE__)
	return ensure(homeDirectory() / "Library" / "Logs" / "OfxGrip");
#elif defined(_WIN32)
	if (const std::filesystem::path local = environmentPath("LOCALAPPDATA"); !local.empty()) {
		return ensure(local / "OfxGrip" / "Logs");
	}
	return ensure(homeDirectory() / "OfxGrip" / "Logs");
#else
	if (const std::filesystem::path state = environmentPath("XDG_STATE_HOME"); !state.empty()) {
		return ensure(state / "ofxgrip" / "log");
	}
	return ensure(homeDirectory() / ".local" / "state" / "ofxgrip" / "log");
#endif
}

std::filesystem::path defaultCacheDirectory(std::string_view pluginId)
{
	// An override for tests and tooling, as with the log directory.
	if (const std::filesystem::path override = environmentPath("OFXGRIP_CACHE_DIR"); !override.empty()) {
		return ensure(override / safeName(pluginId));
	}
#if defined(__APPLE__)
	return ensure(homeDirectory() / "Library" / "Caches" / "OfxGrip" / safeName(pluginId));
#elif defined(_WIN32)
	if (const std::filesystem::path local = environmentPath("LOCALAPPDATA"); !local.empty()) {
		return ensure(local / "OfxGrip" / "Cache" / safeName(pluginId));
	}
	return ensure(homeDirectory() / "OfxGrip" / "Cache" / safeName(pluginId));
#else
	if (const std::filesystem::path cache = environmentPath("XDG_CACHE_HOME"); !cache.empty()) {
		return ensure(cache / "ofxgrip" / safeName(pluginId));
	}
	return ensure(homeDirectory() / ".cache" / "ofxgrip" / safeName(pluginId));
#endif
}

std::filesystem::path defaultUserSupportDirectory(std::string_view pluginId)
{
	if (const std::filesystem::path override = environmentPath("OFXGRIP_SUPPORT_DIR"); !override.empty()) {
		return ensure(override / safeName(pluginId));
	}
#if defined(__APPLE__)
	return ensure(homeDirectory() / "Library" / "Application Support" / "OfxGrip" / safeName(pluginId));
#elif defined(_WIN32)
	if (const std::filesystem::path roaming = environmentPath("APPDATA"); !roaming.empty()) {
		return ensure(roaming / "OfxGrip" / safeName(pluginId));
	}
	return ensure(homeDirectory() / "OfxGrip" / safeName(pluginId));
#else
	if (const std::filesystem::path data = environmentPath("XDG_DATA_HOME"); !data.empty()) {
		return ensure(data / "ofxgrip" / safeName(pluginId));
	}
	return ensure(homeDirectory() / ".local" / "share" / "ofxgrip" / safeName(pluginId));
#endif
}

std::filesystem::path defaultChannelDirectory()
{
	if (const std::filesystem::path override = environmentPath("OFXGRIP_SUPPORT_DIR"); !override.empty()) {
		return override / "Channel";
	}
#if defined(_WIN32)
	if (const std::filesystem::path local = environmentPath("LOCALAPPDATA"); !local.empty()) {
		return local / "OfxGrip" / "Channel";
	}
#endif
	return defaultUserSupportDirectory("Channel");
}

// ---- FileLogger ---------------------------------------------------------------------------------

FileLogger::FileLogger(std::string name) : name_(std::move(name))
{
	path_ = defaultLogDirectory() / (safeName(name_) + ".log");
}

FileLogger::~FileLogger()
{
	if (file_ != nullptr) {
		std::fclose(static_cast<FILE*>(file_));
	}
}

void FileLogger::log(LogLevel level, std::string_view message)
{
	if (level < level_) {
		return;
	}
	std::lock_guard<std::mutex> lock(mutex_);
	if (file_ == nullptr) {
#if defined(_WIN32)
		file_ = _wfopen(path_.c_str(), L"a");
#else
		file_ = std::fopen(path_.c_str(), "a");
#endif
	}
	const char* levelName = "INFO";
	switch (level) {
	case LogLevel::Debug: levelName = "DEBUG"; break;
	case LogLevel::Info: levelName = "INFO"; break;
	case LogLevel::Warning: levelName = "WARN"; break;
	case LogLevel::Error: levelName = "ERROR"; break;
	}
	const std::time_t now = std::time(nullptr);
	char stamp[32] = {0};
	std::tm tmValue{};
#if defined(_WIN32)
	localtime_s(&tmValue, &now);
#else
	localtime_r(&now, &tmValue);
#endif
	std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &tmValue);
	if (file_ != nullptr) {
		std::fprintf(static_cast<FILE*>(file_), "%s %-5s [%s] %.*s\n", stamp, levelName, name_.c_str(), static_cast<int>(message.size()), message.data());
		std::fflush(static_cast<FILE*>(file_));
	}
	if (echo_ || file_ == nullptr) {
		std::fprintf(stderr, "%s %-5s [%s] %.*s\n", stamp, levelName, name_.c_str(), static_cast<int>(message.size()), message.data());
	}
}

OFXGRIP_NAMESPACE_END
