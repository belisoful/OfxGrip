// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SystemServices.hpp
	@brief The plug-in's log and folders, for the parts that belong to no single applied effect.

	Introduced in OfxGrip 0.5.0. An OpenFX instance has a log and folders of its own
	(`HostInstance::log`, `HostInstance::paths`). An AEGrip effect and its features are one object for the
	process, so they use these.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Namespace.hpp>
#include <ofxgrip/core/Services.hpp>

#include <filesystem>
#include <string>
#include <string_view>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! The log of the effect that the host loaded last. It drops every line while none is loaded. Any
    thread. */
LogService& systemLog() noexcept;

/*! Makes a log the one `systemLog` gives, until the object ends. The entry point holds one for each loaded
    effect. */
class SystemLogScope {
public:
	explicit SystemLogScope(LogService& log);
	~SystemLogScope();
	SystemLogScope(const SystemLogScope&) = delete;
	SystemLogScope& operator=(const SystemLogScope&) = delete;

private:
	LogService* log_;
};

/*! The folders of a plug-in, by its OpenFX identifier. They are the ones `HostInstance::paths` gives. */
class SystemPaths final : public PathService {
public:
	explicit SystemPaths(std::string_view pluginId) : pluginId_(pluginId) {}
	std::filesystem::path cacheDirectory() override;
	std::filesystem::path userSupportDirectory() override;
	std::filesystem::path logDirectory() override;
	std::filesystem::path channelDirectory() override;
	/*! Opens an `http`, `https`, or `mailto` link in the user's browser or mail program. Any other link
	    is refused. */
	bool openUrl(std::string_view url) override;
	/*! Shows a file or a folder in the user's file browser. */
	bool reveal(const std::filesystem::path& path) override;

private:
	std::string pluginId_;
};

/*! The plug-in that holds an address of code or data: the `.ofx.bundle` folder, or the file itself where it
    lies in none. Empty when the system does not tell. */
std::filesystem::path pluginFileOf(const void* address);

/*! The folder that holds `Contents/Resources` for a plug-in's file. An OpenFX plug-in is a bundle on every
    system, so it is the bundle that `pluginFileOf` gives. */
std::filesystem::path resourceBundleOf(const std::filesystem::path& pluginFile);

OFXGRIP_AEGRIP_NAMESPACE_END
