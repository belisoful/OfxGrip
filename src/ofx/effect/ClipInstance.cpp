// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/ClipInstance.hpp>

#include <ofxgrip/ofx/api/Actions.hpp>
#include <ofxgrip/ofx/api/SuiteApi.hpp>

OFXGRIP_NAMESPACE_BEGIN

namespace {

template <typename T>
T parsed(const std::string& name, bool (*parse)(std::string_view, T&), T fallback)
{
	T value = fallback;
	return parse(name, value) ? value : fallback;
}

}  // namespace

Components ClipInstance::components() const
{
	return parsed(properties_.get(prop::clip::kComponents, std::string()), &parseOfxComponents, Components::None);
}

BitDepth ClipInstance::depth() const
{
	return parsed(properties_.get(prop::clip::kPixelDepth, std::string()), &parseOfxBitDepth, BitDepth::None);
}

Components ClipInstance::unmappedComponents() const
{
	return parsed(properties_.get(prop::clip::kUnmappedComponents, std::string()), &parseOfxComponents, Components::None);
}

BitDepth ClipInstance::unmappedDepth() const
{
	return parsed(properties_.get(prop::clip::kUnmappedPixelDepth, std::string()), &parseOfxBitDepth, BitDepth::None);
}

Premultiplication ClipInstance::premultiplication() const
{
	return parsed(properties_.get(prop::clip::kPremultiplication, std::string()), &parseOfxPremultiplication, Premultiplication::Premultiplied);
}

std::optional<RectD> ClipInstance::regionOfDefinition(Time time) const
{
	RectD region;
	// Resolve states the project's frame for a clip without an input (Q-RESOLVE-054).
	if (!exists() || !properties_.get(prop::clip::kConnected, true) || ImageEffectApiV1(host_.suites()).clipRegionOfDefinition(raw(), time, region)) {
		return std::nullopt;
	}
	const double k = host_.canonicalScale();
	return RectD{region.x1 * k, region.y1 * k, region.x2 * k, region.y2 * k};
}

OFXGRIP_NAMESPACE_END
