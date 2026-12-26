// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "StoredFrames.hpp"

#include <ofxgrip/core/Uuid.hpp>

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

OFXGRIP_NAMESPACE_END
