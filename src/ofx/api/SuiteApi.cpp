// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/api/SuiteApi.hpp>

OFXGRIP_NAMESPACE_BEGIN

Error ImageEffectApiV1::clipRegionOfDefinition(OfxImageClipHandle clip, Time time, RectD& out) const
{
	OfxRectD region{};
	if (Error e = call<&OfxImageEffectSuiteV1::clipGetRegionOfDefinition>("clipGetRegionOfDefinition", clip, time, &region)) {
		return e;
	}
	out = {region.x1, region.y1, region.x2, region.y2};
	return Error::none();
}

OfxStatus MessageApiV1::message(void* effect, const char* type, const std::string& id, const std::string& text) const
{
	if (raw() == nullptr || raw()->message == nullptr) {
		return kOfxStatErrUnsupported;
	}
	return raw()->message(effect, type, id.c_str(), "%s", text.c_str());
}

OFXGRIP_NAMESPACE_END
