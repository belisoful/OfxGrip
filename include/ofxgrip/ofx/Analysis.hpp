// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Analysis.hpp
	@brief The analysis pass of a manifest-based effect: it runs the object trackers and the effect's
	       per-frame hook over a clip.

	Introduced in OfxGrip 0.3.0. The pass and its records are in the feature `Analysis` since OfxGrip
	0.5.0.
*/
#pragma once

#include <ofxgrip/ofx/features/Analysis.hpp>

OFXGRIP_NAMESPACE_BEGIN

class Effect;

/*! Runs a pass over the effect's clip. */
AnalysisResult runAnalysis(Effect& effect, const AnalysisRequest& request);

OFXGRIP_NAMESPACE_END
