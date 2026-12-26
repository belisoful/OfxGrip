// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FrameworkParams.hpp
	@brief Declares parameters under the names and identifiers an author cannot use.

	Introduced in OfxGrip 0.5.0. The features and the adapters use it. An author declares parameters
	through `ParamSetDescriptor`.
*/
#pragma once

#include <ofxgrip/ofx/effect/ParamSetDescriptor.hpp>

OFXGRIP_NAMESPACE_BEGIN

class FrameworkParams {
public:
	/*! The declarations, to change what the host is told. */
	static std::deque<ParamDeclaration>& declarations(ParamSetDescriptor& params) { return params.declarations_; }
	/*! Declares a parameter under any name. An `id` of the reserved range is allowed. Without one the
	    framework assigns it. */
	static ParamDeclaration& declare(ParamSetDescriptor& params, std::string name, ParamType type, ParameterId id = kParameterIdNone);
	static ChoiceBuilder addChoice(ParamSetDescriptor& params, const char* name) { return {params, declare(params, name, ParamType::Choice)}; }
	static BooleanBuilder addBoolean(ParamSetDescriptor& params, const char* name) { return {params, declare(params, name, ParamType::Boolean)}; }
};

OFXGRIP_NAMESPACE_END
