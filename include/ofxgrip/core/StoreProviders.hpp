// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  StoreProviders.hpp
	@brief The registration of the store providers: `fxfactory` (`FxFactoryLicensing.hpp`) and
	       `storekit` (`StoreKitLicensing.hpp`).

	`StoreProviders.cpp` is the one source that includes a store provider. A new store adds its own
	files and one registration there.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

OFXGRIP_NAMESPACE_BEGIN

/*! Adds the store providers to the registry's built-in providers and returns true. The source of
    the `Licensing` feature calls it when the program loads, so every plug-in with licensing has the
    stores by name. A program that links `OfxGrip::stores` without the feature calls it itself. Further calls do
    nothing. Introduced in OfxGrip 0.5.0. */
bool registerStoreLicensingProviders();

OFXGRIP_NAMESPACE_END
