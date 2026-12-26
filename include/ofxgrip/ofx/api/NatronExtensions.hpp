// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  NatronExtensions.hpp
	@brief The property names Natron adds beyond the OpenFX standard and Nuke's extensions.

	Introduced in OfxGrip 0.5.0. OfxGrip declares them itself so no Natron header is needed. An effect
	uses them through `ext/Natron.hpp`.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

OFXGRIP_NAMESPACE_BEGIN
namespace natron {

/*! Host descriptor: 1 on Natron, whatever host name it states (Q-NATRON-001). */
inline constexpr const char* kPropIsNatron = "NatronOfxHostIsNatron";
/*! Host descriptor: 1 when the options of a choice can change on an instance. */
inline constexpr const char* kPropDynamicChoices = "NatronOfxParamHostPropSupportsDynamicChoices";
/*! Host and choice descriptor: 1 makes a slash in an option start a submenu. */
inline constexpr const char* kPropCascadingChoice = "NatronOfxParamPropChoiceCascading";
/*! Host and effect descriptor: the components the host's channel switches start with, or none. */
inline constexpr const char* kPropChannelSelector = "NatronOfxImageEffectPropChannelSelector";
/*! Host and effect descriptor: 1 when the host adds a mask and applies it. */
inline constexpr const char* kPropHostMasking = "kNatronOfxImageEffectPropHostMasking";
/*! Host and effect descriptor: 1 when the host adds a mix control and applies it. */
inline constexpr const char* kPropHostMixing = "kNatronOfxImageEffectPropHostMixing";
/*! Host and effect descriptor: the handles the host draws, one string each. */
inline constexpr const char* kPropNativeOverlays = "NatronOfxPropNativeOverlays";
/*! Host, effect, and parameter descriptor: 1 when a description is Markdown. */
inline constexpr const char* kPropDescriptionIsMarkdown = "NatronOfxPropDescriptionIsMarkdown";
/*! Effect instance: the planes the user added to the output. */
inline constexpr const char* kPropExtraPlanes = "NatronOfxExtraCreatedPlanes";
/*! The components of an image with two channels. */
inline constexpr const char* kComponentXY = "NatronOfxImageComponentXY";

/*! The parts of the string that names a custom plane. */
inline constexpr const char* kPlaneNamePrefix = "NatronOfxImageComponentsPlaneName_";
inline constexpr const char* kPlaneLabelPart = "_PlaneLabel_";
inline constexpr const char* kPlaneChannelsLabelPart = "_ChannelsLabel_";
inline constexpr const char* kPlaneChannelPart = "_Channel_";

/*! The parts of the string that names a native overlay. */
inline constexpr const char* kOverlayTypePart = "NatronNativeOverlayType";
inline constexpr const char* kOverlayParameterPart = "NatronNativeOverlayParameterName";

}  // namespace natron
OFXGRIP_NAMESPACE_END
