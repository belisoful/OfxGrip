// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  EntryPoint.hpp
	@brief Exports an AEGrip effect from an OpenFX bundle.

	Introduced in OfxGrip 0.5.0.

	@code
	OFXGRIP_AEGRIP_EFFECT(SoftenEffect, "com.example.Soften")
	@endcode

	A bundle with several effects calls `registerEffect` for each in the function it gives
	`OFXGRIP_BUNDLE`.

	OpenFX has two version numbers. The major one is the effect's major version. The minor one is
	`minor * 100 + bugfix`.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Effect.hpp>
#include <ofxgrip/ofx/effect/PluginRegistry.hpp>

#include <memory>
#include <string>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! Registers an effect under a reverse-DNS identifier, which a project saves. Returns the index of its
    slot, or -1 when the bundle is full or has the identifier already. A problem of the declaration goes
    to the log and fails the load. */
int registerEffect(std::string identifier, EffectMaker make);

template <typename T>
int registerEffect(std::string identifier)
{
	return registerEffect(std::move(identifier), [] { return std::make_unique<T>(); });
}

OFXGRIP_AEGRIP_NAMESPACE_END

/*! Exports a bundle with one effect. Place it at global scope, once per bundle. */
#define OFXGRIP_AEGRIP_EFFECT(EffectClass, identifier)                 \
	static void ofxgripRegisterAegripEffect()                          \
	{                                                                  \
		::ofxgrip::aegrip::registerEffect<EffectClass>(identifier);    \
	}                                                                  \
	OFXGRIP_BUNDLE(ofxgripRegisterAegripEffect)
