// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InstanceTracker.hpp
	@brief The former place of the instance tracker, and its former name.

	Introduced in OfxGrip 0.3.0. This is FxGrip's `FxGripInstanceTracker`. The feature is
	`InstanceTracker` since OfxGrip 0.5.0, and its registry holds `ImageEffect` pointers. A
	manifest-based effect sets `trackInstances`, and its instances are grouped by the manifest UUID, or
	by the OpenFX identifier without one.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/ofx/features/InstanceTracker.hpp>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The former name of `InstanceTracker`. It stays for one minor release. */
using InstanceTrackerExtension = InstanceTracker;

OFXGRIP_FXGRIP_NAMESPACE_END
