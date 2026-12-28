// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "StoredFrames.hpp"

#include <ofxgrip/core/Uuid.hpp>

#include <optional>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

LoadedFrames loadStoredFrames(HostInstance& host, std::string_view key, const char* spillFolder, const char* what, FrameData& data)
{
	LoadedFrames result;
	const std::filesystem::path spill = host.paths().cacheDirectory() / spillFolder;
	Bytes stored;
	if (host.state().load(key, stored).ok()) {
		FrameData loaded;
		if (Error e = FrameData::decode(stored, spill, loaded)) {
			host.log().warning(std::string("The stored ") + what + " is unreadable and was discarded: " + e.describe());
		} else {
			data = std::move(loaded);
			result.found = true;
		}
	}
	data.setSpillDirectory(spill);
	if (data.instanceUuid.empty()) {
		data.instanceUuid = makeUuid();
		result.fresh = true;
	}
	return result;
}

void startNewFiles(FrameData& data, bool keepsRecords)
{
	FrameData fresh;
	fresh.frameDuration = data.frameDuration;
	fresh.instanceUuid = makeUuid();
	fresh.header = data.header;
	fresh.setSpillDirectory(data.spillDirectory());
	fresh.setSpillThreshold(data.spillThreshold());
	if (keepsRecords) {
		for (const long frame : data.frames()) {
			if (std::optional<Bytes> record = data.at(frame)) {
				fresh.set(frame, std::move(*record));
			}
		}
	}
	data = std::move(fresh);
}

OFXGRIP_NAMESPACE_END
