// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  DialogRequest.hpp
	@brief Runs a function on the host's UI thread, through the OpenFX dialog suite.

	Introduced in OfxGrip 0.5.0. No live host has confirmed the action's arguments: OpenFX states
	that the action receives the pointer the request passed.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>

#include <functional>

OFXGRIP_NAMESPACE_BEGIN

class ImageEffect;

/*! Asks the host to run `dialog` where a native window may open. `Unsupported` when the host has
    no dialog suite. The function runs at most once, and not after the instance ends. */
Error requestDialog(ImageEffect& effect, std::function<void()> dialog);

namespace detail {
/*! Runs the request the dialog action names. Returns false for a pointer that is no request. */
bool runDialog(const void* token);
/*! Drops the requests of an instance that ends. */
void dropDialogs(const ImageEffect& effect) noexcept;
}  // namespace detail

OFXGRIP_NAMESPACE_END
