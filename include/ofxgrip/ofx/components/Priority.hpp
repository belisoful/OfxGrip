// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Priority.hpp
	@brief The order in which components and event observers run.

	Introduced in OfxGrip 0.5.0 as a header of its own; the numbers date from 0.1.0.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

OFXGRIP_NAMESPACE_BEGIN

/*! Delivery priorities. Lower runs first. */
inline constexpr int kPriorityFirst = -20;
inline constexpr int kPriorityDefault = 10;
inline constexpr int kPriorityLast = 20;
/*! The priorities the framework reserves for its own bookkeeping, as FxGrip reserves −18, −17,
    and −14. Extensions that must run after the parameter model is current use values above
    `kPriorityFrameworkFlush`; those that must precede capture use values below
    `kPriorityFrameworkCapture`. */
inline constexpr int kPriorityFrameworkCapture = -18;
inline constexpr int kPriorityFrameworkReconstruct = -17;
inline constexpr int kPriorityFrameworkFlush = -14;
/*! The blocks work on an output one after the other: the alpha product first, then the channels,
    then the mask and the mix. */
inline constexpr int kPriorityUnpremultiply = 5;
inline constexpr int kPriorityChannelSelect = 6;
inline constexpr int kPriorityMaskMix = 7;

OFXGRIP_NAMESPACE_END
