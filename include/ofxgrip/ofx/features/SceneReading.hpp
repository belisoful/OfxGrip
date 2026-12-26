// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SceneReading.hpp
	@brief The reading of the camera and light parameters, and what their declarations share.

	Introduced in OfxGrip 0.5.0. An adapter reads a scene from its own kind of parameters with it.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Scene.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <functional>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

inline constexpr double kSceneFocalLength = 50.0;
inline constexpr double kSceneSensorHeight = 24.0;
/*! The camera distance at which the layer plane fills the frame. */
inline constexpr Point3D kSceneCameraPosition{0, 0, kSceneFocalLength / kSceneSensorHeight};

/*! Where the scene's parameters are read from, by name. */
struct SceneSource {
	std::function<bool(const std::string& name)> has;
	std::function<Error(const std::string& name, Time time, Value& out)> read;
};

/*! Reads the scene at a time. `frameRate` sets the spacing of the camera samples. */
Error captureScene(const SceneSource& source, Time time, double frameRate, SceneSnapshot& out);

OFXGRIP_NAMESPACE_END
