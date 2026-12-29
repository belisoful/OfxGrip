// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Namespace.hpp
	@brief The namespace of the AEGrip adapter, `ofxgrip::aegrip`.

	Introduced in OfxGrip 0.5.0. The adapter declares and renders an effect the way AEGrip does, on
	OpenFX hosts. Its model is AEGrip's native API at commit `d25b0c2`. It includes no file of AEGrip or of Adobe.

	Several names exist in both `ofxgrip` and `ofxgrip::aegrip`, such as `RenderFrame`. An effect says
	`using namespace ofxgrip::aegrip` alone. That namespace also holds the names of the tools an effect
	uses (`CoreNames.hpp`).
*/
#pragma once

#include <ofxgrip/adapters/aegrip/CoreNames.hpp>

/*! Opens and closes `ofxgrip::aegrip`. */
#define OFXGRIP_AEGRIP_NAMESPACE_BEGIN OFXGRIP_NAMESPACE_BEGIN namespace aegrip {
#define OFXGRIP_AEGRIP_NAMESPACE_END } OFXGRIP_NAMESPACE_END
