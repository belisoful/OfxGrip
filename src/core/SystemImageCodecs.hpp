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
#elif defined(_WIN32)
/*! Adds the Windows Imaging Component's JPEG and HEIF codecs. */
void addWicCodecs(CodecMap& codecs);
#endif

#if defined(__linux__)
/*! Whether zlib (`libz.so.1`) and liblzma (`liblzma.so.5`) opened. Each opens once, at run time. */
bool linuxZlibAvailable() noexcept;
bool linuxLzmaAvailable() noexcept;
/*! Raw DEFLATE at level 5, the Compression library's zlib format. Nothing unless smaller. */
std::optional<Bytes> linuxDeflate(std::span<const std::uint8_t> data);
std::optional<Bytes> linuxInflate(std::span<const std::uint8_t> block, std::size_t length);
/*! The xz container at preset 6, the Compression library's LZMA format. Nothing unless smaller. */
std::optional<Bytes> linuxXzCompress(std::span<const std::uint8_t> data);
std::optional<Bytes> linuxXzDecompress(std::span<const std::uint8_t> block, std::size_t length);
#endif

OFXGRIP_NAMESPACE_END
