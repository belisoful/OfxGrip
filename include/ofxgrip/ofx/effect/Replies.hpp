// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Replies.hpp
	@brief Writes an effect's answers to the out-arguments of an action.

	Introduced in OfxGrip 0.5.0. A rectangle is in the effect's canonical units, and the writer
	converts it to the host's (`HostInstance::canonicalScale`).
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/ofx/api/PropertySet.hpp>
#include <ofxgrip/ofx/effect/HostInstance.hpp>

#include <map>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The host's render scale as the effect sees it when its canonical units are `k` times the
    host's (Q-RESOLVE-041). */
Point2D toEffectScale(Point2D hostScale, double k) noexcept;

Error writeRegionOfDefinition(const RectD& region, double canonicalScale, const PropertySet& outArgs);
void writeRegionsOfInterest(const std::map<std::string, RectD>& regions, double canonicalScale, const PropertySet& outArgs);
/*! Leaves out a clip the instance lacks, and a clip the host states no range for
    (Q-RESOLVE-037). */
void writeFramesNeeded(HostInstance& host, const std::map<std::string, std::vector<FrameRange>>& frames, const PropertySet& outArgs);
/*! An empty clip name stands for `Source`, or for the first input where the context has no
    `Source`. */
void writeIdentity(const std::string& clip, Time time, const std::vector<std::string>& inputs, const PropertySet& outArgs);
Error writeTimeDomain(const FrameRange& range, const PropertySet& outArgs);
Error writeOutputColourspace(const std::string& name, const PropertySet& outArgs);

OFXGRIP_NAMESPACE_END
