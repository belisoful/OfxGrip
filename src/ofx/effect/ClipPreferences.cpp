// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/ClipPreferences.hpp>

#include <ofxgrip/ofx/api/Actions.hpp>

#include "ofxImageEffect.h"

OFXGRIP_NAMESPACE_BEGIN

void writeClipPreferences(const ClipPreferences& preferences, const PropertySet& outArgs)
{
	for (const auto& [clip, components] : preferences.components) {
		outArgs.setString(("OfxImageClipPropComponents_" + clip).c_str(), ofxComponentsName(components));
	}
	for (const auto& [clip, depth] : preferences.depths) {
		outArgs.setString(("OfxImageClipPropDepth_" + clip).c_str(), ofxBitDepthName(depth));
	}
	for (const auto& [clip, par] : preferences.pixelAspects) {
		outArgs.setDouble(("OfxImageClipPropPAR_" + clip).c_str(), par);
	}
	if (preferences.frameRate) {
		outArgs.setDouble(kOfxImageEffectPropFrameRate, *preferences.frameRate);
	}
	if (preferences.fieldOrder) {
		outArgs.setString(kOfxImageClipPropFieldOrder, ofxFieldName(*preferences.fieldOrder));
	}
	if (preferences.premultiplication) {
		outArgs.setString(kOfxImageEffectPropPreMultiplication, ofxPremultiplicationName(*preferences.premultiplication));
	}
	outArgs.setInt(kOfxImageClipPropContinuousSamples, preferences.continuousSamples ? 1 : 0);
	outArgs.setInt(kOfxImageEffectFrameVarying, preferences.frameVarying ? 1 : 0);
}

OFXGRIP_NAMESPACE_END
