// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FrameworkParams.hpp
	@brief Declares the framework's own parameters on a native effect, whose names an author cannot
	       use.
*/
#pragma once

#include <ofxgrip/ofx/effect/ParamSetDescriptor.hpp>

OFXGRIP_NAMESPACE_BEGIN

class FrameworkParams {
public:
	static ChoiceBuilder addChoice(ParamSetDescriptor& params, const char* name) { return {params, params.declare(name, ParamType::Choice)}; }
	static BooleanBuilder addBoolean(ParamSetDescriptor& params, const char* name) { return {params, params.declare(name, ParamType::Boolean)}; }
};

OFXGRIP_NAMESPACE_END
