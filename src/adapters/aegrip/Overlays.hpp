// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Overlays.hpp
	@brief The overlay of an AEGrip effect: its own control, the panels of its parameters' controls, and
	       a handle for each point.
*/
#pragma once

#include "ParameterMap.hpp"

#include <ofxgrip/adapters/aegrip/EffectControl.hpp>
#include <ofxgrip/ofx/effect/ParamSet.hpp>

#include <memory>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! Whether an effect needs an overlay. */
bool hasOverlay(const EffectDeclaration& declaration) noexcept;

/*! Makes the overlay. `native` speaks the native identifiers. `host` hears of a handle's writes. Every
    reference outlives the overlay. */
std::unique_ptr<OverlayControl> makeOverlay(const EffectDeclaration& declaration, const ParameterMap& map, OverlayParameters& native, ControlHost& host, UiParameters& overlay, UiParameters& panels);

OFXGRIP_AEGRIP_NAMESPACE_END
