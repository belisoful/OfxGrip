// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The codecs the operating system provides, for the built-in codec table. Internal to core.
#pragma once

#include <ofxgrip/core/ImageCompression.hpp>

#include <map>
#include <memory>

OFXGRIP_NAMESPACE_BEGIN

using CodecMap = std::map<Compression, std::shared_ptr<const ImageCodec>>;

#if defined(__APPLE__)
/*! Adds ImageIO's JPEG, HEIC, and AVIF encoders that this Mac has. */
void addImageIOCodecs(CodecMap& codecs);
#endif

OFXGRIP_NAMESPACE_END
