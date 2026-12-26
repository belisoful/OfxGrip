// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  I18n.hpp
	@brief The localization of a manifest, and the former name of the feature behind it.

	Introduced in OfxGrip 0.3.0. This is FxGrip's `FxGripI18N`. A manifest that sets
	`internationalize` is localized at describe time through the string table of the bundle, and the
	parameter traffic of its instances at run time. The feature is `Localization` since OfxGrip 0.5.0.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/adapters/fxgrip/Manifest.hpp>
#include <ofxgrip/core/StringTable.hpp>
#include <ofxgrip/ofx/features/Localization.hpp>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! Rewrites the manifest's user-visible text through the table: parameter labels and hints,
    option labels, string defaults, the effect name, the About menu rows, and preset names. */
void localizeManifest(EffectManifest& manifest, const StringTable& table);

/*! The former name of `Localization`. It stays for one minor release. */
using I18nExtension = Localization;

OFXGRIP_FXGRIP_NAMESPACE_END
