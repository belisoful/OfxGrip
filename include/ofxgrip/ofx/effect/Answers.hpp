// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Answers.hpp
	@brief The values an effect answers the host's questions with.

	Introduced in OfxGrip 0.5.0. A hook returns an empty optional to keep the host's default.
	Regions are in canonical coordinates.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/ofx/effect/ClipPreferences.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The region each input clip is read in. A clip left out keeps the host's default. */
using ClipRegions = std::map<std::string, RectD>;
/*! The frames each input clip is read at. */
using ClipFrames = std::map<std::string, std::vector<FrameRange>>;

/*! The output is a frame of an input, unchanged. */
struct Identical {
	std::string clip;          /*!< Empty names `Source`, or the first input of a context without it. */
	std::optional<Time> time;  /*!< Unset is the render's time, or a retimer's source time. */
	bool operator==(const Identical&) const = default;
};

OFXGRIP_NAMESPACE_END
