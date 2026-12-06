// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file       CompressedImage.hpp
	@abstract   An immutable image that keeps its pixels compressed in memory.
	@discussion Introduced in OfxGrip 0.5.0. This is OfxGrip's form of FxGrip's
	            `FxGripImageBuffer`. The pixels compress once, when the image is made, and stay
	            compressed, so `encode` writes the stored bytes with no second pass. `pixels`
	            decompresses on demand. The layout is an OfxGrip depth and component set, the same
	            pair an `ImageDesc` carries.
*/
#pragma once

#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/ImageCompression.hpp>

#include <memory>
#include <optional>
#include <span>

OFXGRIP_NAMESPACE_BEGIN

/*! An immutable image that keeps its pixels compressed. Introduced in OfxGrip 0.5.0.
    @discussion A lossless codec keeps the pixels exact. When the codec is unavailable, fails, or
    does not shrink the pixels, the image stores them verbatim and `compression()` reads `None`.
    Copies share the stored bytes. The image is safe to read from many threads.

    `converted` changes the layout through an RGBA intermediate in floats:
    - RGB to RGBA adds an opaque alpha. RGBA to RGB drops it.
    - RGBA to Alpha keeps the alpha. RGB to Alpha takes the Rec. 709 luminance.
    - Alpha to RGB or RGBA writes the value to every channel.
    - Integer components map to [0, 1]. A float written to an integer depth clamps to [0, 1].
      Floats pass unclamped between the float depths. */
class CompressedImage {
public:
	/*! The quality a lossy codec gets when the caller names none. */
	static constexpr float kDefaultQuality = 0.75f;

	/*! Copies and compresses the pixels of a view. Row 0 is the view's `bounds.y1` row.
	    Nothing for an invalid view. */
	static std::optional<CompressedImage> make(const ImageView& view, Compression compression, float quality = kDefaultQuality);
	/*! Copies and compresses pixel rows `rowBytes` apart. Nothing when the geometry is invalid,
	    `rowBytes` is smaller than a packed row, or `pixels` is too short. */
	static std::optional<CompressedImage> make(std::span<const std::uint8_t> pixels, std::size_t rowBytes, const ImageGeometry& geometry, Compression compression, float quality = kDefaultQuality);

	const ImageGeometry& geometry() const noexcept { return geometry_; }
	int width() const noexcept { return geometry_.width; }
	int height() const noexcept { return geometry_.height; }
	BitDepth depth() const noexcept { return geometry_.depth; }
	Components components() const noexcept { return geometry_.components; }
	/*! The codec the payload is stored with. `None` when the pixels are stored verbatim. */
	Compression compression() const noexcept { return compression_; }
	/*! The lossy quality the payload was encoded with, in [0, 1]. */
	float quality() const noexcept { return quality_; }
	/*! The bytes of one packed row. */
	std::size_t rowBytes() const noexcept { return geometry_.rowBytes(); }
	/*! The byte count of the decompressed pixels. */
	std::size_t uncompressedLength() const noexcept { return geometry_.byteCount(); }
	/*! The stored payload. */
	std::span<const std::uint8_t> payload() const noexcept { return *payload_; }

	/*! The packed pixels, row 0 first. Nothing when the payload does not decode, including
	    when no codec for `compression()` is registered. */
	std::optional<Bytes> pixels() const;
	/*! The pixels in an `ImageBuffer` whose bounds are (0, 0, width, height), row 0 at y 0. */
	std::optional<ImageBuffer> toImage() const;
	/*! The image in another layout, compressed again. Nothing when the payload does not decode
	    or the layout is invalid. */
	std::optional<CompressedImage> converted(BitDepth depth, Components components, Compression compression, float quality = kDefaultQuality) const;

	/*! Serializes the geometry, codec, quality, and payload. */
	Bytes encode() const;
	/*! Restores an image `encode` wrote. Nothing for a malformed or inconsistent input. The
	    payload is checked only when `pixels` decodes it. */
	static std::optional<CompressedImage> decode(std::span<const std::uint8_t> data);

	/*! Equal when the geometry and the decoded pixels agree. The codecs may differ. */
	bool operator==(const CompressedImage& other) const;

private:
	CompressedImage(const ImageGeometry& geometry, Compression compression, float quality, std::shared_ptr<const Bytes> payload)
	: geometry_(geometry), compression_(compression), quality_(quality), payload_(std::move(payload))
	{
	}
	static CompressedImage fromPacked(Bytes packed, const ImageGeometry& geometry, Compression compression, float quality);

	ImageGeometry geometry_;
	Compression compression_{Compression::None};
	float quality_{kDefaultQuality};
	std::shared_ptr<const Bytes> payload_;
};

OFXGRIP_NAMESPACE_END
