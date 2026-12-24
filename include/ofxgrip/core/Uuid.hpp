// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Uuid.hpp
	@brief Random identifiers for records and messages.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <string>

OFXGRIP_NAMESPACE_BEGIN

/*! A random version 4 UUID in uppercase. Any thread may call it. Introduced in OfxGrip 0.5.0. */
std::string makeUuid();

OFXGRIP_NAMESPACE_END
