// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SceneExtension.hpp
	@brief The manifest records of the camera and light parameters, and the former name of the feature
	       that captures them.

	Introduced in OfxGrip 0.5.0. FxGrip reads the host's camera and lights. The feature is
	`SceneCapture`. A manifest-based effect gets it with the `scene` property, which
	`addSceneParameters` sets.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/adapters/fxgrip/Manifest.hpp>
#include <ofxgrip/adapters/fxgrip/Parameters.hpp>
#include <ofxgrip/ofx/features/SceneCapture.hpp>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The number of parameter IDs `addSceneParameters` uses for `lightCount` lights.
    Introduced in OfxGrip 0.5.0. */
constexpr ParameterId sceneParameterCount(unsigned lightCount) noexcept
{
	return 7 + 8 * static_cast<ParameterId>(lightCount);
}

/*! Appends the camera group and `lightCount` light groups (at most
    `kMaximumSceneLightParameters`) to the manifest with consecutive IDs from `firstId`, and sets
    the `scene` property. Returns the first ID after them. Introduced in OfxGrip 0.5.0. */
ParameterId addSceneParameters(EffectManifest& manifest, ParameterId firstId, unsigned lightCount);

/*! Reads the scene at a time from the scene parameters. `frameRate` sets the spacing of the
    camera samples. Introduced in OfxGrip 0.5.0. */
Error captureScene(ParameterService& parameters, Time time, double frameRate, SceneSnapshot& out);

/*! The former name of `SceneCapture`. It stays for one minor release. */
using SceneExtension = SceneCapture;

OFXGRIP_FXGRIP_NAMESPACE_END
