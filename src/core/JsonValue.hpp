// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  JsonValue.hpp
	@brief The JSON forms of a value, shared by the readers of a manifest and of a kernel's metadata
	       block. Private to the library.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

namespace json {

/*! The error for a record that breaks the vocabulary, naming the JSON path. */
Error fail(const std::string& path, const std::string& why);
/*! Reads a scalar, a point, a color, or a string. Returns false for any other shape. */
bool readValue(const nlohmann::json& j, Value& out);
/*! Reads a number or an array of numbers. */
bool readDoubles(const nlohmann::json& j, std::vector<double>& out);

}  // namespace json

OFXGRIP_NAMESPACE_END
