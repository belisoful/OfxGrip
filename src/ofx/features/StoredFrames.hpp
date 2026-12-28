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

/*! Gives the data files of its own for its large records, before records change. A duplicate of the effect
    and the saved project can name the files it has now, so those stay. `keepsRecords` says whether the data
    keeps its records. One whose file is gone is left out. */
void startNewFiles(FrameData& data, bool keepsRecords);

OFXGRIP_NAMESPACE_END
