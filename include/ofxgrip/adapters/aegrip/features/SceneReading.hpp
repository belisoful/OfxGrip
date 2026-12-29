// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SceneReading.hpp
	@brief The camera and the lights an effect has as parameters.

	Introduced in OfxGrip 0.5.0. `Space` declares the parameters, and OfxGrip's `captureScene` reads them.
	Every parameter animates.

	- The unit is the height of the layer. The layer is a plane of height 1 at the origin, x to the right,
	  y up, and z toward the viewer. The first camera frames it exactly.
	- A place is three sliders, X, Y, and Z.
	- A camera has a place, a target, a roll, a focal length on a sensor 24 mm high, and its near and far
	  planes.
	- A light has a kind, which is Off at first, a color, an intensity, a place, a target it points at, and a
	  spot's cone and falloff angles.

	AEGrip's list starts with a checkbox for the camera and the lights of the composition. OpenFX has no
	composition, so the list leaves it out, and `Space` keeps its identifier free.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Namespace.hpp>
#include <ofxgrip/ofx/features/SceneCapture.hpp>
#include <ofxgrip/ofx/features/SceneReading.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

using ofxgrip::captureScene;
using ofxgrip::kMaximumSceneLightParameters;
using ofxgrip::kSceneCameraPosition;
using ofxgrip::kSceneFocalLength;
using ofxgrip::kSceneSensorHeight;
using ofxgrip::sceneParameterKey;
using ofxgrip::SceneSnapshot;
using ofxgrip::SceneSource;

/*! The kinds of a light, as keys and labels, in the menu's order. */
inline constexpr std::array<std::pair<std::string_view, std::string_view>, 5> kSceneLightKinds{
	{{"off", "Off"}, {"ambient", "Ambient"}, {"directional", "Directional"}, {"point", "Point"}, {"spot", "Spot"}}};

/*! One parameter of the scene. */
struct SceneParameter {
	enum class Form : std::uint8_t {
		Group = 0,  /*!< Holds the parameters after it, up to the next group. */
		Number,
		Angle,      /*!< Degrees on a dial. */
		Color,
		Menu,       /*!< One of `kSceneLightKinds`. */
	};
	Form form{Form::Number};
	std::string key;
	std::string label;
	double value{0};
	double minimum{0};
	double maximum{0};
	double shownMinimum{0};
	double shownMaximum{0};
	std::string hint;
	/*! A rule over the keys (`core/Rules.hpp`). */
	std::string visibleWhen;
};

/*! The parameters in the panel's order: the camera, and up to `kMaximumSceneLightParameters` lights. */
std::vector<SceneParameter> sceneParameters(unsigned lightCount);

OFXGRIP_AEGRIP_NAMESPACE_END
