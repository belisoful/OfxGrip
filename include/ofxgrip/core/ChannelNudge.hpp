// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ChannelNudge.hpp
	@brief The Resolve script a companion runs to wake a plug-in's instances, so each applies the
	       presets waiting in its channel inbox.

	Introduced in OfxGrip 0.5.0. OpenFX lets an instance write its parameters only inside certain
	host callbacks, so a preset a companion drops in the inbox waits for the next one
	(`ChannelRelay.hpp`). A change to the instance's hidden `ofxgrip_channel` integer is such a
	callback. Resolve's scripting API reaches an OpenFX effect's parameters only on the Fusion
	page, where the effect is a Fusion tool whose inputs carry the OpenFX parameter names. The
	script walks the Fusion compositions of every clip in the current timeline, finds each tool
	of the plug-in, and advances its `ofxgrip_channel` input. Edit-page and Color-page instances
	have no scripting route; they apply the presets at their next parameter change or sync.

	Given the channel folder, the script also states the current timeline's size in the channel
	(`ChannelTimelineSize`), so Edit-page and Color-page instances that see a reduced size at a
	reduced playback resolution learn the full one at their next action (Q-RESOLVE-041). The
	menu's Lua has no file library, so the script exports an EDL whose file name carries the
	process and the size.

	Two ways to run the script:

	- Resolve Studio with external scripting allowed → `fuscript -l lua <file>`
	  (`resolveFuscriptPath`).
	- Either edition → the user runs the file from Workspace > Scripts after the companion writes
	  it into `resolveUtilityScriptsDirectory` (Q-RESOLVE-038).
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>

#include <filesystem>
#include <string>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! The Lua text that wakes every Fusion-page instance of a plug-in in the current timeline and,
    given the channel folder, states the timeline's size there. The script prints the count it
    woke and the size it stated. */
std::string resolveChannelNudgeScript(std::string_view pluginId, const std::filesystem::path& channelDirectory = {});
/*! The current user's Resolve folder for Workspace > Scripts > Utility, from the home or
    application-data folder of the running OS. Empty when the OS names none. */
std::filesystem::path resolveUtilityScriptsDirectory();
/*! Where Resolve installs `fuscript` on the running OS. */
std::filesystem::path resolveFuscriptPath();
/*! The script's file name for a plug-in display name: `OfxGrip Channel - <name>.lua`, with the
    characters a file system refuses replaced. */
std::string resolveChannelNudgeFileName(std::string_view displayName);
/*! Writes the script into a folder, creating it. `written` receives the file path. Given the
    channel folder, the script states the timeline size, and its `Timeline` folder is created. */
Error writeResolveChannelNudgeScript(const std::filesystem::path& directory, std::string_view pluginId, std::string_view displayName, std::filesystem::path* written = nullptr, const std::filesystem::path& channelDirectory = {});

OFXGRIP_NAMESPACE_END
