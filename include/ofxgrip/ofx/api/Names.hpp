// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Names.hpp
	@brief The parameter and clip names OpenFX or the framework reserves, and the label rule.

	Introduced in OfxGrip 0.5.0.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <string>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! The OpenFX name of the hidden instance-state parameter. */
inline constexpr const char* kInstanceStateParameterKey = "ofxgrip_state";


/*! The prefix of every parameter name the framework declares. An effect's own names do not use it. */
inline constexpr std::string_view kReservedNamePrefix = "ofxgrip_";

/*! The clips the specification names. Every context has `Output`. */
inline constexpr const char* kClipOutput = "Output";
/*! The input of a filter, a retimer, and a paint effect. */
inline constexpr const char* kClipSource = "Source";
/*! The two inputs of a transition. */
inline constexpr const char* kClipSourceFrom = "SourceFrom";
inline constexpr const char* kClipSourceTo = "SourceTo";
/*! The alpha-only stroke of a paint effect. */
inline constexpr const char* kClipBrush = "Brush";
/*! How far a transition has run, 0 to 1. The host writes it and the effect only reads it. */
inline constexpr const char* kParamTransition = "Transition";
/*! The source frame a retimer shows. The host writes it and the effect only reads it. */
inline constexpr const char* kParamSourceTime = "SourceTime";

/*! Sanitizes a label for hosts whose plug-in cache writer escapes only quotes (Q-OFX-ANY-001).
    `<`, `>`, `&`, and control characters become spaces. Strict mode also puts a `?` in place of each byte
    that is not a part of well-formed UTF-8, which the cache's reader refuses. Since OfxGrip 0.5.0 it
    keeps letters outside ASCII. */
std::string sanitizeLabel(const std::string& text, bool strict);

OFXGRIP_NAMESPACE_END
