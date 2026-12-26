// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  HostProbe.hpp
	@brief Reads what a host states about itself into a `HostProfile`.

	Introduced in OfxGrip 0.5.0.
*/
#pragma once

#include <ofxgrip/ofx/host/HostProfile.hpp>
#include <ofxgrip/ofx/api/Suites.hpp>

OFXGRIP_NAMESPACE_BEGIN

/*! The profile of the host the suites came from: its identity, its capabilities, and the quirks
    they imply. */
HostProfile probeHost(const Suites& suites);

OFXGRIP_NAMESPACE_END
