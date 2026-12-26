// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  KernelBackends.hpp
	@brief Registers the GPU kernel backends of this build with the kernel engine.

	Introduced in OfxGrip 0.5.0.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

OFXGRIP_NAMESPACE_BEGIN

/*! The first call registers the backends this build links. It comes before the first render, from an
    effect's description or its load action. */
void registerKernelBackends();

OFXGRIP_NAMESPACE_END
