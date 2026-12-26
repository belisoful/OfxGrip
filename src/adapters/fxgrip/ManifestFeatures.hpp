// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ManifestFeatures.hpp
	@brief Makes the native features of a manifest-based effect from its manifest.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Extension.hpp>
#include <ofxgrip/ofx/features/About.hpp>
#include <ofxgrip/ofx/features/Debug.hpp>
#include <ofxgrip/ofx/features/InstanceTracker.hpp>
#include <ofxgrip/ofx/features/Licensing.hpp>
#include <ofxgrip/ofx/features/Localization.hpp>
#include <ofxgrip/ofx/features/Versioning.hpp>
#include <ofxgrip/ofx/features/Visibility.hpp>

#include <memory>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

class Effect;
class OfxHostServices;

std::unique_ptr<Versioning> manifestVersioning(Effect& effect);
std::unique_ptr<Visibility> manifestVisibility(Effect& effect);
std::unique_ptr<About> manifestAbout(Effect& effect);
std::unique_ptr<Debug> manifestDebug(Effect& effect);
std::unique_ptr<Licensing> manifestLicensing(OfxHostServices& services);
std::unique_ptr<InstanceTracker> manifestInstanceTracker(Effect& effect);
/*! Null without the property `internationalize` or a table in the bundle. */
std::unique_ptr<Localization> manifestLocalization(Effect& effect);
/*! The extension that localizes the `Api…` events of the instance. */
std::unique_ptr<Extension> localizedTraffic(const Localization& localization);

OFXGRIP_FXGRIP_NAMESPACE_END
