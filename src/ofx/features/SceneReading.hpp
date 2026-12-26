// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SceneReading.hpp
	@brief The reading of the camera and light parameters, and what their declarations share.
*/
#pragma once

#include "../effect/ParamAccess.hpp"

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Scene.hpp>
#include <ofxgrip/core/Types.hpp>

OFXGRIP_NAMESPACE_BEGIN

inline constexpr double kSceneFocalLength = 50.0;
inline constexpr double kSceneSensorHeight = 24.0;
/*! The camera distance at which the layer plane fills the frame. */
inline constexpr Point3D kSceneCameraPosition{0, 0, kSceneFocalLength / kSceneSensorHeight};

/*! Reads the scene at a time. `frameRate` sets the spacing of the camera samples. */
Error captureScene(const ParamAccess& params, Time time, double frameRate, SceneSnapshot& out);

OFXGRIP_NAMESPACE_END
