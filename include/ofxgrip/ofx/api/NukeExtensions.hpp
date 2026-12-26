// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  NukeExtensions.hpp
	@brief The property, action, and suite names Nuke adds beyond the OpenFX standard, and the
	       tables of its suites.

	Introduced in OfxGrip 0.5.0. Natron has most of them too. OfxGrip declares them itself so no
	Foundry header is needed. An effect uses them through `ext/Nuke.hpp`.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include "ofxCore.h"
#include "ofxImageEffect.h"

OFXGRIP_NAMESPACE_BEGIN
namespace nuke {

// ---- planes and views -------------------------------------------------------------------------------

/*! Host and effect descriptor: 1 when more than the color of a clip can be fetched. */
inline constexpr const char* kPropMultiPlanar = "uk.co.thefoundry.OfxImageEffectPropMultiPlanar";
/*! Effect descriptor: what the host does with the planes the effect does not make (`PassThrough`). */
inline constexpr const char* kPropPassThroughComponents = "uk.co.thefoundry.OfxImageEffectPropPassThroughComponents";
/*! Clip instance: the planes the clip has. */
inline constexpr const char* kClipPropPlanesPresent = "uk.co.thefoundry.OfxImageEffectClipPropPlanesPresent";
/*! In-argument of the render action: the planes to render. Absent means the color plane. */
inline constexpr const char* kPropRenderPlanes = "OfxImageEffectPropRenderPlanes";
/*! Asks which planes an effect reads and makes. */
inline constexpr const char* kActionGetClipComponents = "uk.co.thefoundry.OfxImageEffectActionGetClipComponents";
/*! Out-argument of that action: this and a clip's name hold the clip's planes. */
inline constexpr const char* kPropNeededPlanesPrefix = "uk.co.thefoundry.OfxNeededComp_";
inline constexpr const char* kPropPassThroughClip = "uk.co.thefoundry.ImageEffectPropPassThroughClip";
inline constexpr const char* kPropPassThroughTime = "uk.co.thefoundry.ImageEffectPropPassThroughTime";
inline constexpr const char* kPropPassThroughView = "uk.co.thefoundry.ImageEffectPropPassThroughView";

inline constexpr const char* kPlaneColour = "uk.co.thefoundry.OfxImagePlaneColour";
inline constexpr const char* kPlaneForwardMotion = "uk.co.thefoundry.OfxImagePlaneForwardMotionVector";
inline constexpr const char* kPlaneBackwardMotion = "uk.co.thefoundry.OfxImagePlaneBackMotionVector";
inline constexpr const char* kPlaneDisparityLeft = "uk.co.thefoundry.OfxImagePlaneStereoDisparityLeft";
inline constexpr const char* kPlaneDisparityRight = "uk.co.thefoundry.OfxImagePlaneStereoDisparityRight";
/*! The components of a motion plane and of a disparity plane. Both have two channels. */
inline constexpr const char* kComponentMotionVectors = "uk.co.thefoundry.OfxImageComponentMotionVectors";
inline constexpr const char* kComponentStereoDisparity = "uk.co.thefoundry.OfxImageComponentStereoDisparity";

/*! In-argument of the actions of a view-aware effect: the view. */
inline constexpr const char* kPropView = "uk.co.thefoundry.OfxImageEffectPropView";
/*! Effect descriptor: 1 when the effect uses views. */
inline constexpr const char* kPropViewAware = "uk.co.thefoundry.OfxImageEffectPropViewAware";
/*! Effect descriptor: whether every view looks the same (`ViewInvariance`). */
inline constexpr const char* kPropViewInvariance = "uk.co.thefoundry.OfxImageEffectPropViewInvariance";
/*! Asks a view-aware effect for its frames, in place of frames-needed. */
inline constexpr const char* kActionGetFrameViewsNeeded = "uk.co.thefoundry.OfxImageEffectActionGetFrameViewsNeeded";
/*! Out-argument of that action: this and a clip's name hold triples of first frame, last frame, and view. */
inline constexpr const char* kPropFrameRangeViewPrefix = "OfxImageClipPropFrameRangeView_";

inline constexpr const char* kPlaneSuite = "uk.co.thefoundry.FnOfxImageEffectPlaneSuite";

struct PlaneSuiteV1 {
	OfxStatus (*clipGetImagePlane)(OfxImageClipHandle clip, OfxTime time, const char* plane, const OfxRectD* region, OfxPropertySetHandle* image);
};

struct PlaneSuiteV2 {
	OfxStatus (*clipGetImagePlane)(OfxImageClipHandle clip, OfxTime time, int view, const char* plane, const OfxRectD* region, OfxPropertySetHandle* image);
	OfxStatus (*clipGetRegionOfDefinition)(OfxImageClipHandle clip, OfxTime time, int view, OfxRectD* bounds);
	OfxStatus (*getViewName)(OfxImageEffectHandle effect, int view, const char** name);
	OfxStatus (*getViewCount)(OfxImageEffectHandle effect, int* count);
};

// ---- transforms ---------------------------------------------------------------------------------------

/*! Host and effect descriptor: 1 when a transform can stand for an image. Nuke has it on the
    descriptor only (Q-NUKE-027). */
inline constexpr const char* kPropCanTransform = "FnOfxImageEffectCanTransform";
/*! Asks an effect for its matrix in place of a render. */
inline constexpr const char* kActionGetTransform = "uk.co.thefoundry.FnOfxImageEffectActionGetTransform";
/*! Nine numbers, row by row, from a pixel of the source to a pixel of the output. */
inline constexpr const char* kPropMatrix = "FnOfxPropMatrix2D";

// ---- the control panel --------------------------------------------------------------------------------

/*! Parameter descriptor: what follows the parameter (`Layout`). */
inline constexpr const char* kParamPropLayoutHint = "OfxParamPropLayoutHint";
/*! Parameter descriptor: the pixels before the next parameter of the same line. */
inline constexpr const char* kParamPropLayoutPadWidth = "OfxParamPropLayoutPadWidth";
/*! Group descriptor: 1 shows the group as a tab. */
inline constexpr const char* kParamPropGroupIsTab = "FnOfxParamPropGroupIsTab";

// ---- cameras --------------------------------------------------------------------------------------------

inline constexpr const char* kCameraSuite = "NukeOfxCameraSuite";
using CameraHandle = struct NukeOfxCameraStruct*;

struct CameraSuiteV1 {
	OfxStatus (*cameraDefine)(OfxImageEffectHandle descriptor, const char* name, OfxPropertySetHandle* properties);
	OfxStatus (*cameraGetHandle)(OfxImageEffectHandle instance, const char* name, CameraHandle* camera, OfxPropertySetHandle* properties);
	OfxStatus (*cameraGetPropertySet)(CameraHandle camera, OfxPropertySetHandle* properties);
	/*! Reads `count` numbers of the parameter called `name`. */
	OfxStatus (*cameraGetParameter)(CameraHandle camera, const char* name, double time, int view, double* values, int count);
};

inline constexpr const char* kCameraProjection = "projection_mode";
inline constexpr const char* kCameraFocalLength = "focal";
inline constexpr const char* kCameraHorizontalAperture = "haperture";
inline constexpr const char* kCameraVerticalAperture = "vaperture";
inline constexpr const char* kCameraNear = "near";
inline constexpr const char* kCameraFar = "far";
inline constexpr const char* kCameraWindowTranslate = "win_translate";
inline constexpr const char* kCameraWindowScale = "win_scale";
inline constexpr const char* kCameraWindowRoll = "winroll";
inline constexpr const char* kCameraFocalPoint = "focal_point";
inline constexpr const char* kCameraPositionMatrix = "position_matrix";

}  // namespace nuke
OFXGRIP_NAMESPACE_END
