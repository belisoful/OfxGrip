// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SuiteAvailability.hpp
	@brief Which suites the host vends.

	The header is new in OfxGrip 0.5.0. The struct was in `HostProfile.hpp` before.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

OFXGRIP_NAMESPACE_BEGIN

/*! Which suites the host vends, with the function pointers validated where a host is known to
    advertise a suite it does not implement (Q-RESOLVE-007). */
struct SuiteAvailability {
	bool property{false};
	bool imageEffect{false};
	bool parameter{false};
	bool memory{false};
	bool multiThread{false};
	bool messageV1{false};
	bool messageV2{false};          /*!< Vended with every function pointer non-null. */
	bool messageV2Vended{false};    /*!< Vended at all; false here with `messageV2Vended` true is Q-RESOLVE-007. */
	bool progressV1{false};
	bool progressV2{false};
	bool progressV2Vended{false};
	bool timeLine{false};
	bool parametric{false};
	bool openGLRender{false};
	bool draw{false};
	bool interact{false};
	bool dialog{false};
	bool camera{false};             /*!< Nuke's camera extension. Introduced in OfxGrip 0.5.0. */
	bool planesV1{false};           /*!< Nuke's plane extension. Introduced in OfxGrip 0.5.0. */
	bool planesV2{false};           /*!< The same with views. Introduced in OfxGrip 0.5.0. */
	bool operator==(const SuiteAvailability&) const = default;
};

OFXGRIP_NAMESPACE_END
