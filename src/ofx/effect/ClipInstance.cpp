// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/ClipInstance.hpp>

#include <ofxgrip/ofx/api/Actions.hpp>
#include <ofxgrip/ofx/api/SuiteApi.hpp>

#include "ofxImageEffect.h"

#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

template <typename T>
T parsed(const std::string& name, bool (*parse)(std::string_view, T&), T fallback)
{
	T value = fallback;
	return parse(name, value) ? value : fallback;
}

bool viewOf(const Suites& suites, OfxPropertySetHandle imageHandle, ImageView& out)
{
	PropertySet props(suites.property, imageHandle);
	ImageDesc desc;
	const std::vector<int> bounds = props.getInts(kOfxImagePropBounds);
	const std::vector<int> rod = props.getInts(kOfxImagePropRegionOfDefinition);
	if (bounds.size() == 4) {
		desc.bounds = RectI{bounds[0], bounds[1], bounds[2], bounds[3]};
	}
	desc.regionOfDefinition = rod.size() == 4 ? RectI{rod[0], rod[1], rod[2], rod[3]} : desc.bounds;
	parseOfxBitDepth(props.getString(kOfxImageEffectPropPixelDepth, std::string(kOfxBitDepthFloat), 0), desc.depth);
	parseOfxComponents(props.getString(kOfxImageEffectPropComponents, std::string(kOfxImageComponentRGBA), 0), desc.components);
	parseOfxPremultiplication(props.getString(kOfxImageEffectPropPreMultiplication, std::string(kOfxImagePreMultiplied), 0), desc.premultiplication);
	const double par = props.getDouble(kOfxImagePropPixelAspectRatio, 1.0, 0);
	desc.pixelAspect = par > 0.0 ? par : 1.0;
	void* data = props.getPointer(kOfxImagePropData).value_or(nullptr);
	const int rowBytes = props.getInt(kOfxImagePropRowBytes, 0, 0);
	desc.components = imageComponents(desc, rowBytes);
	out.desc = desc;
	out.data = static_cast<std::uint8_t*>(data);
	out.rowBytes = rowBytes != 0 ? rowBytes : static_cast<std::ptrdiff_t>(desc.minimumRowBytes());
	return data != nullptr;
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

Error ClipInstance::image(Time time, HostFrame& out) const
{
	if (!exists()) {
		return Error::make(ErrorCode::NotFound, "No such clip").with("clip", name_);
	}
	const Suites& suites = host_.suites();
	auto held = std::make_shared<HostImage>();
	held->suites = &suites;
	if (suites.imageEffect->clipGetImage(raw(), time, nullptr, &held->handle) != kOfxStatOK || held->handle == nullptr) {
		return Error::make(ErrorCode::HostCall, "The host supplied no image").with("clip", name_);
	}
	HostFrame frame;
	if (!viewOf(suites, held->handle, frame.view)) {
		return Error::make(ErrorCode::HostCall, "The host's image has no data").with("clip", name_);
	}
	frame.time = time;
	frame.owner = std::move(held);
	out = std::move(frame);
	return Error::none();
}

OFXGRIP_NAMESPACE_END
