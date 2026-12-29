// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InputFrames.hpp
	@brief The effect's input outside a render, from the clip functions, and the host's progress window.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/InputFrames.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <memory>
#include <string>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! Lends the frame of `Source` at a time of the host. */
Error readInputFrame(ImageEffect& effect, Time time, const InputUse& use);
std::unique_ptr<ProgressDialog> newProgressDialog(ImageEffect& effect, const std::string& title);

OFXGRIP_AEGRIP_NAMESPACE_END
