// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file       ImageCompression.hpp
	@abstract   The codecs a `CompressedImage` stores its pixels with, the LZ4 block codec, the
	            compression envelope, and the seam a provider adds codecs through.
	@discussion Introduced in OfxGrip 0.5.0. This is OfxGrip's form of FxGrip's
	            `FxGripImageCompression`. The raw codec values match FxGrip's. OfxGrip builds in
	            the LZ4 block format, written from its public specification, so a payload decodes
	            the same on every platform. On macOS the Compression library also provides LZFSE,
	            zlib (raw DEFLATE), and LZMA (the xz container), and ImageIO provides JPEG, HEIC,
	            and AVIF where the system encodes them, all in FxGrip's payload formats. On Linux
	            zlib and liblzma, opened at run time, provide zlib and LZMA in the same formats, so
	            those payloads move between the two. On Windows the Imaging Component provides
	            JPEG and HEIC in FxGrip's payload format, so a payload from either system decodes
	            on the other where the other has a decoder for its container. Every other codec
	            comes from an `ImageCodec` a provider registers.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! A codec a payload is stored with. The raw values match FxGrip's `FxGripCompression` and are
    stable: `CompressedImage::encode` writes them. Introduced in OfxGrip 0.5.0. */
enum class Compression : std::uint8_t {
	None = 0,   /*!< The payload holds the pixels verbatim. */
	LZFSE = 1,  /*!< Lossless. Needs a registered codec. */
	LZ4 = 2,    /*!< Lossless. Built in. */
	Zlib = 3,   /*!< Lossless. Needs a registered codec. */
	LZMA = 4,   /*!< Lossless. Needs a registered codec. */
	JPEG = 5,   /*!< Lossy. Needs a registered codec. */
	HEIC = 6,   /*!< Lossy. Needs a registered codec. */
	AVIF = 7,   /*!< Lossy. Needs a registered codec. */
};

/*! The codec's name: `none`, `lzfse`, `lz4`, `zlib`, `lzma`, `jpeg`, `heic`, `avif`. */
std::string_view toString(Compression compression) noexcept;
/*! True for JPEG, HEIC, and AVIF, whose encode discards information. */
bool isLossy(Compression compression) noexcept;

/*! The pixel layout a codec encodes. Rows are tightly packed, row 0 first. */
struct ImageGeometry {
	int width{0};
	int height{0};
	BitDepth depth{BitDepth::None};
	Components components{Components::None};

	std::size_t pixelBytes() const noexcept { return bytesPerComponent(depth) * componentCount(components); }
	std::size_t rowBytes() const noexcept { return pixelBytes() * static_cast<std::size_t>(width > 0 ? width : 0); }
	std::size_t byteCount() const noexcept { return rowBytes() * static_cast<std::size_t>(height > 0 ? height : 0); }
	/*! Whether the layout names pixels, and their byte count fits a signed size. */
	bool valid() const noexcept { return width > 0 && height > 0 && pixelBytes() > 0 && static_cast<std::uint64_t>(height) <= static_cast<std::uint64_t>(PTRDIFF_MAX) / rowBytes(); }
	bool operator==(const ImageGeometry&) const = default;
};

/*! A codec a provider adds. Introduced in OfxGrip 0.5.0.
    @discussion `encode` returns nothing when it cannot encode the pixels, and the buffer then
    stores them verbatim. A lossless codec returns nothing as well when its output is not
    smaller than the input. `decode` returns exactly `geometry.byteCount()` bytes or nothing. A
    lossy codec reads `quality` in [0, 1]; a lossless codec ignores it. Both run on any thread. */
class ImageCodec {
public:
	virtual ~ImageCodec() = default;
	virtual Compression compression() const noexcept = 0;
	virtual std::optional<Bytes> encode(const ImageGeometry& geometry, std::span<const std::uint8_t> pixels, float quality) const = 0;
	virtual std::optional<Bytes> decode(const ImageGeometry& geometry, std::span<const std::uint8_t> payload) const = 0;
};

/*! The codecs a process can use. Introduced in OfxGrip 0.5.0.
    @discussion LZ4 is always present, on macOS LZFSE, zlib, LZMA, and ImageIO's lossy codecs,
    on Linux zlib and LZMA when their libraries open, and on Windows the Imaging Component's JPEG
    and HEIC. A HEIC encode on a Windows machine without a HEIF encoder returns nothing. A
    provider registers the others, normally when its plug-in binary loads. A
    registered codec replaces an earlier one with the same `compression`, a built-in one
    included, and removing it restores the built-in one. Lookups are safe on render threads. */
class ImageCodecs {
public:
	static void add(std::shared_ptr<const ImageCodec> codec);
	static void remove(Compression compression);
	/*! The codec for `compression`, or null for `None` and for a codec nobody registered. */
	static std::shared_ptr<const ImageCodec> find(Compression compression);
	static bool isAvailable(Compression compression) { return compression == Compression::None || find(compression) != nullptr; }
};

/*! Compresses bytes with the LZ4 block format. Nothing when the output is not smaller.
    Introduced in OfxGrip 0.5.0. */
std::optional<Bytes> lz4Compress(std::span<const std::uint8_t> data);
/*! Decompresses an LZ4 block of exactly `length` bytes. Nothing for a malformed block or any
    other length. Introduced in OfxGrip 0.5.0. */
std::optional<Bytes> lz4Decompress(std::span<const std::uint8_t> block, std::size_t length);

/*! The byte count below which `envelopeCompress` leaves data as it is. */
inline constexpr std::size_t kEnvelopeThresholdDefault = 4096;

/*! Wraps data in OfxGrip's compression envelope when a lossless codec shrinks it.
    Introduced in OfxGrip 0.5.0.
    @discussion The envelope records the codec and the exact length, so `envelopeDecompress`
    restores the data with nothing else. The data stays as it is when any of these holds:
    - `compression` is `None`, lossy, or unavailable,
    - the data is shorter than `minimumLength`,
    - the codec does not make it smaller.
    The envelope's signature cannot begin OfxGrip's state blob (`OGST1:`) or a binary property
    list, so data a caller never compressed passes through `envelopeDecompress` unchanged. */
Bytes envelopeCompress(std::span<const std::uint8_t> data, Compression compression, std::size_t minimumLength = kEnvelopeThresholdDefault);
/*! Restores data `envelopeCompress` wrapped, and returns data without the signature unchanged.
    A truncated or corrupt envelope is an error. Introduced in OfxGrip 0.5.0. */
Error envelopeDecompress(std::span<const std::uint8_t> data, Bytes& out);

OFXGRIP_NAMESPACE_END
