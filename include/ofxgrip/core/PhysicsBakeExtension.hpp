// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  PhysicsBakeExtension.hpp
	@brief The former place of the physics bake, and its former name.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripPhysicsBake`, which reads its bake once and
	never writes it back. The feature is `PhysicsBake`. A manifest-based effect gets it with the
	`physicsBake` property.
*/
#pragma once

#include <ofxgrip/ofx/features/PhysicsBake.hpp>

OFXGRIP_NAMESPACE_BEGIN

/*! The former name of `PhysicsBake`. It stays for one minor release. */
using PhysicsBakeExtension = PhysicsBake;

OFXGRIP_NAMESPACE_END
