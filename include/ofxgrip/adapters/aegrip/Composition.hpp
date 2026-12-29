// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Composition.hpp
	@brief The camera and the lights of the composition an effect's layer is in.

	Introduced in OfxGrip 0.5.0. After Effects gives them to an AEGrip effect. OpenFX has no composition, so
	`PreRender::camera` and `PreRender::lights` give nothing. The types are here for an effect that runs on
	both hosts. The units are full-size pixels of the composition, with x to the right, y down, and z away
	from the viewer.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <array>
#include <cstdint>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! A matrix. The first three rows are where the x, y, and z axes go, and the last row is
    where the origin goes. */
using CompositionMatrix = std::array<std::array<double, 4>, 4>;

/*! The camera that shows the composition. It looks along its z axis. */
struct CompositionCamera {
	CompositionMatrix toWorld{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
	/*! The distance at which a pixel of the composition has its own size. */
	double distanceToImagePlane{0};
	/*! The size of the image plane: the composition's. */
	double imageWidth{0};
	double imageHeight{0};
	bool operator==(const CompositionCamera&) const = default;
};

enum class CompositionLightKind : std::uint8_t {
	Parallel = 0,
	Spot,
	Point,
	Ambient,
};

/*! A light layer that is on at the time. It shines along its z axis. */
struct CompositionLight {
	CompositionLightKind kind{CompositionLightKind::Point};
	CompositionMatrix toWorld{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
	RGB color{1, 1, 1};
	double intensity{1};    /*!< 1 for the panel's 100 percent. */
	double coneAngle{90};   /*!< A spot's full angle in degrees. */
	double coneFeather{0};  /*!< The part of the cone that fades, 0 to 1. */
	bool operator==(const CompositionLight&) const = default;
};

OFXGRIP_AEGRIP_NAMESPACE_END
