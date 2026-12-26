// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Resolve.hpp
	@brief What DaVinci Resolve adds to OpenFX, for a native effect.

	Introduced in OfxGrip 0.5.0. Every call is safe on every host. On another host a declaration
	has no effect and a question answers nothing (Q-RESOLVE-024, Q-RESOLVE-029, Q-RESOLVE-032).
*/
#pragma once

#include <ofxgrip/ofx/api/Actions.hpp>
#include <ofxgrip/ofx/api/ResolveExtensions.hpp>
#include <ofxgrip/ofx/effect/EffectDescriptor.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <optional>
#include <string>

OFXGRIP_NAMESPACE_BEGIN
namespace resolve {

enum class Page : std::uint8_t {
	None = 0,  /*!< Another host, or an instance Resolve makes to read a project. */
	Edit,
	Color,
	Fusion,
};

enum class Eye : std::uint8_t {
	MonoOrLeft = 0,
	Right,
};

/*! Whether the host has the extensions. */
bool available(const HostProfile& host) noexcept;

/*! Declares that each output pixel depends only on the same input pixel. Resolve then runs the
    effect when it generates a LUT. */
void declareNoSpatialAwareness(EffectDescriptor& effect);
/*! Declares that the effect accepts planar images. `planarImages` then tells for each render. The
    views of a planar frame hold the buffer's address and bounds, and their pixel accessors do not
    apply. Not verified on a live host. */
void declarePlanarImages(EffectDescriptor& effect);

/*! The page the instance was made on. */
Page page(const ImageEffect& effect);
/*! The source media's path. The Edit and Color pages state it. */
std::optional<std::string> sourceFilePath(const ImageEffect& effect);
/*! The source frame of a render. */
std::optional<int> sourceFrame(const RenderArgs& args) noexcept;
Eye eye(const RenderArgs& args) noexcept;
bool planarImages(const RenderArgs& args) noexcept;
/*! Whether the clip's image is for a thumbnail. */
bool thumbnail(const ClipInstance& clip);

}  // namespace resolve
OFXGRIP_NAMESPACE_END
