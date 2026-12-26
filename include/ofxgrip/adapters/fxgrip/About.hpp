// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  About.hpp
	@brief The manifest record of the About menu, and the former name of its feature.

	Introduced in OfxGrip 0.3.0. This is FxGrip's `FxGripAboutMenu` lowered to a standard choice
	parameter, because OpenFX hosts have no custom inspector views (Q-RESOLVE-019). The feature is
	`About` since OfxGrip 0.5.0.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/adapters/fxgrip/Manifest.hpp>
#include <ofxgrip/ofx/features/About.hpp>

#include <string>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The choice parameter that presents the menu. Carries no state and never animates. */
ParameterSpec aboutMenuParameter(const AboutMenu& menu, ParameterId id, std::string key);

/*! The former name of `About`. It stays for one minor release. */
using AboutExtension = About;

OFXGRIP_FXGRIP_NAMESPACE_END
