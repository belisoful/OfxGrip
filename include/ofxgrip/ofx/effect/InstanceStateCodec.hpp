// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InstanceStateCodec.hpp
	@brief The text form of the hidden `ofxgrip_state` parameter.

	Introduced in OfxGrip 0.5.0. Saved projects hold this text, so its format does not change: the
	prefix `OGST1:`, then base64 of one record per blob. A record is a 16-bit key length, the key, a
	32-bit data length, and the data, little-endian.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <map>
#include <string>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! The text for a set of blobs. */
std::string encodeInstanceState(const std::map<std::string, Bytes>& blobs);
/*! Reads the text back. Empty text holds no blob. Returns false for any other text it cannot
    read. */
bool decodeInstanceState(std::string_view text, std::map<std::string, Bytes>& blobs);

OFXGRIP_NAMESPACE_END
