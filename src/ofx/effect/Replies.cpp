// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/Replies.hpp>

#include "ofxColour.h"
#include "ofxImageEffect.h"

#include <algorithm>

OFXGRIP_NAMESPACE_BEGIN

Point2D toEffectScale(Point2D hostScale, double k) noexcept
{
	return {hostScale.x / k, hostScale.y / k};
}

Error writeRegionOfDefinition(const RectD& region, double k, const PropertySet& outArgs)
{
	return outArgs.setDoubles(kOfxImageEffectPropRegionOfDefinition, {region.x1 / k, region.y1 / k, region.x2 / k, region.y2 / k});
}

void writeRegionsOfInterest(const std::map<std::string, RectD>& regions, double k, const PropertySet& outArgs)
{
	for (const auto& [clip, rect] : regions) {
		const std::string name = "OfxImageClipPropRoI_" + clip;
		outArgs.setDoubles(name.c_str(), {rect.x1 / k, rect.y1 / k, rect.x2 / k, rect.y2 / k});
	}
}

void writeFramesNeeded(HostInstance& host, const std::map<std::string, std::vector<FrameRange>>& frames, const PropertySet& outArgs)
{
	for (const auto& [clip, ranges] : frames) {
		if (ranges.empty() || host.clipHandle(clip) == nullptr) {
			continue;
		}
		const std::string name = "OfxImageClipPropFrameRange_" + clip;
		// Q-RESOLVE-037: the host has no range property for an unconnected clip, and its
		// clips can report connected when they are not (Q-RESOLVE-002).
		if (host.profile().has(Quirk::FramesNeededRangeMissingUnconnected) && !outArgs.has(name.c_str())) {
			const std::string page = host.resolvePage().empty() ? std::string() : " on the " + host.resolvePage() + " page";
			host.logOnce("The host states no frame range for clip " + clip + page + " (Q-RESOLVE-037)");
			continue;
		}
		std::vector<double> values;
		values.reserve(ranges.size() * 2);
		for (const FrameRange& range : ranges) {
			values.push_back(std::min(range.first, range.last));
			values.push_back(std::max(range.first, range.last));
		}
		if (Error e = outArgs.setDoubles(name.c_str(), values)) {
			host.log().warning("The host refused the frames needed for clip " + clip + ": " + e.describe());
		}
	}
}

void writeIdentity(const std::string& clip, Time time, const std::vector<std::string>& inputs, const PropertySet& outArgs)
{
	std::string name = clip;
	if (name.empty()) {
		const bool hasSource = std::find(inputs.begin(), inputs.end(), kOfxImageEffectSimpleSourceClipName) != inputs.end();
		name = hasSource || inputs.empty() ? std::string(kOfxImageEffectSimpleSourceClipName) : inputs.front();
	}
	outArgs.setString(kOfxPropName, name);
	outArgs.setDouble(kOfxPropTime, time);
}

Error writeTimeDomain(const FrameRange& range, const PropertySet& outArgs)
{
	return outArgs.setDoubles(kOfxImageEffectPropFrameRange, {std::min(range.first, range.last), std::max(range.first, range.last)});
}

Error writeOutputColourspace(const std::string& name, const PropertySet& outArgs)
{
	return outArgs.setString(kOfxImageClipPropColourspace, name);
}

OFXGRIP_NAMESPACE_END
