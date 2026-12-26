// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Namespace.hpp
	@brief The namespace of the FxGrip adapter, `ofxgrip::fxgrip`.

	Introduced in OfxGrip 0.5.0. The adapter declares and observes an effect the way FxGrip does. The
	names of the native layer and of the tools are visible in it.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

/*! Opens and closes `ofxgrip::fxgrip`. */
#define OFXGRIP_FXGRIP_NAMESPACE_BEGIN OFXGRIP_NAMESPACE_BEGIN namespace fxgrip {
#define OFXGRIP_FXGRIP_NAMESPACE_END } OFXGRIP_NAMESPACE_END
