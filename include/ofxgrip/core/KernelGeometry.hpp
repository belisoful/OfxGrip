// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  KernelGeometry.hpp
	@brief Where a kernel's metadata places its images, and where the kernel draws.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripShaderGeometry`. Everything is in canonical
	coordinates, the space of an OpenFX position parameter, so a proxy render and an image of another
	resolution need no case of their own.
*/
#pragma once

#include <ofxgrip/core/KernelMetadata.hpp>
#include <ofxgrip/core/KernelValues.hpp>
#include <ofxgrip/core/Transform2D.hpp>

#include <optional>

OFXGRIP_NAMESPACE_BEGIN

/*! The transform from an image's own region to where the output shows it. The image's center goes to
    the placement's position. A scale of 0 or less, or a missing value, gives a transform without an
    inverse, and the output shows nothing of the image. */
Transform2D kernelPlacementTransform(const KernelPlacement& placement, const KernelValueMap& values, const RectD& region) noexcept;

/*! The union of the metadata's draw areas. Empty when it declares none, or none covers anything. */
RectD kernelDrawBounds(const KernelMetadata& metadata, const KernelValueMap& values) noexcept;

OFXGRIP_NAMESPACE_END
