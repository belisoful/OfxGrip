// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  AnalysisExtension.hpp
	@brief The former place of the analysis feature, and its former name.

	Introduced in OfxGrip 0.3.0. This is FxGrip's `FxGripAnalysis`. The feature is `Analysis` since
	OfxGrip 0.5.0. A manifest-based effect gets it with an analyzer control, an object tracker, or the
	`analysis` property.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/ofx/features/Analysis.hpp>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The former name of `Analysis`. It stays for one minor release. */
using AnalysisExtension = Analysis;

OFXGRIP_FXGRIP_NAMESPACE_END
