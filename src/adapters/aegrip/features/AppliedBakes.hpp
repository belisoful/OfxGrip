// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*! The bakes of the applied effects, which `PhysicsBake` keeps and `Space` reads. */
#pragma once

#include "../AppliedComponents.hpp"

#include <ofxgrip/adapters/aegrip/features/SimulationBake.hpp>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

struct PhysicsBake::Applied : AppliedComponents<SimulationBake> {};

OFXGRIP_AEGRIP_NAMESPACE_END
