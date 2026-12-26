// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Debug.hpp
	@brief The manifest record of the debug menu, and the former name of its feature.

	Introduced in OfxGrip 0.3.0. This is FxGrip's `FxGripDebugMenu` lowered to a standard choice
	parameter. Two gates must both allow it: the manifest property `debugMenu` and the factory's
	`allowsDebugFeatures()`, so a compiled override blocks a manifest edit from re-enabling the
	menu in a release. A parameter carrying `AppFlag::NoDebug` stays hidden; one carrying
	`AppFlag::InDebugMode` starts hidden and shows only in debug mode. The feature is `Debug` since
	OfxGrip 0.5.0.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/adapters/fxgrip/Manifest.hpp>
#include <ofxgrip/ofx/features/Debug.hpp>

#include <string>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The choice parameter that presents the menu, with the rows of `Debug::rows`. */
ParameterSpec debugMenuParameter(ParameterId id, std::string key, bool licensing = false);

/*! The former name of `Debug`. It stays for one minor release. */
using DebugExtension = Debug;

OFXGRIP_FXGRIP_NAMESPACE_END
