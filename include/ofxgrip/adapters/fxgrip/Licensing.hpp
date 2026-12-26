// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Licensing.hpp
	@brief The manifest records of the licensing parameters, and the former name of the feature.

	Introduced in OfxGrip 0.4.0. This is FxGrip's `FxGripLicensing` in C++
	(`Research/Comparison.md` §3.14). The feature is `Licensing` since OfxGrip 0.5.0. A manifest-based
	effect gets it with the manifest's `licensing` declaration.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/adapters/fxgrip/Manifest.hpp>
#include <ofxgrip/ofx/features/Licensing.hpp>

#include <string>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The hidden toggle that mirrors whether the product is licensed. Carries no state. */
ParameterSpec licenseStatusParameter(ParameterId id, std::string key);
/*! The momentary menu of the store's actions the provider implements. Row 0 is the title. */
ParameterSpec licensingMenuParameter(const LicensingSpec& spec, const LicensingProvider* provider, ParameterId id, std::string key);

/*! The former name of `Licensing`. It stays for one minor release. */
using LicensingExtension = Licensing;

OFXGRIP_FXGRIP_NAMESPACE_END
