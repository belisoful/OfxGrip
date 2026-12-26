// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  StoredFrames.hpp
	@brief The loading of a `FrameData` that a feature saves with its instance.
*/
#pragma once

#include <ofxgrip/core/FrameData.hpp>
#include <ofxgrip/ofx/effect/HostInstance.hpp>

#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

struct LoadedFrames {
	bool found{false};
	bool fresh{false};  /*!< The data got its UUID now, so it is saved at the next flush. */
};

/*! Reads the data saved under `key`, with its large records in the cache folder `spillFolder`. Data
    that cannot be read is discarded with a warning that calls it `what`. */
LoadedFrames loadStoredFrames(HostInstance& host, std::string_view key, const char* spillFolder, const char* what, FrameData& data);

OFXGRIP_NAMESPACE_END
