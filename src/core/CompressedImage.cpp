// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/CompressedImage.hpp>

#include <ofxgrip/core/Codec.hpp>

#include <algorithm>
#include <cstring>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr std::string_view kMagic = "OGCI";
constexpr std::uint8_t kCodecVersion = 1;

constexpr float kLumaRed = 0.2126f;
constexpr float kLumaGreen = 0.7152f;
constexpr float kLumaBlue = 0.0722f;

bool validLayout(BitDepth depth, Components components) noexcept
{
	return bytesPerComponent(depth) > 0 && componentCount(components) > 0;
}

void readPixel(const std::uint8_t* pixel, BitDepth depth, Components components, float rgba[4]) noexcept
{
	switch (components) {
	case Components::Alpha:
		rgba[0] = rgba[1] = rgba[2] = rgba[3] = readComponent(pixel, depth, 0);
		break;
	case Components::XY:
		rgba[0] = readComponent(pixel, depth, 0);
		rgba[1] = readComponent(pixel, depth, 1);
		rgba[2] = 0.0f;
		rgba[3] = 1.0f;
		break;
	case Components::RGB:
	case Components::RGBA:
		rgba[0] = readComponent(pixel, depth, 0);
		rgba[1] = readComponent(pixel, depth, 1);
		rgba[2] = readComponent(pixel, depth, 2);
		rgba[3] = components == Components::RGBA ? readComponent(pixel, depth, 3) : 1.0f;
		break;
	case Components::None:
		break;
	}
}

void writePixel(std::uint8_t* pixel, BitDepth depth, Components target, Components source, const float rgba[4]) noexcept
{
	switch (target) {
	case Components::Alpha:
		// RGB has no alpha, so its matte is the luminance.
		writeComponent(pixel, depth, 0, source == Components::RGB ? kLumaRed * rgba[0] + kLumaGreen * rgba[1] + kLumaBlue * rgba[2] : rgba[3]);
		break;
	case Components::XY:
		writeComponent(pixel, depth, 0, rgba[0]);
		writeComponent(pixel, depth, 1, rgba[1]);
		break;
	case Components::RGB:
	case Components::RGBA:
		writeComponent(pixel, depth, 0, rgba[0]);
		writeComponent(pixel, depth, 1, rgba[1]);
		writeComponent(pixel, depth, 2, rgba[2]);
		if (target == Components::RGBA) {
			writeComponent(pixel, depth, 3, rgba[3]);
		}
		break;
	case Components::None:
		break;
	}
}

}  // namespace

CompressedImage CompressedImage::fromPacked(Bytes packed, const ImageGeometry& geometry, Compression compression, float quality)
{
	const float q = std::clamp(quality, 0.0f, 1.0f);
	if (compression != Compression::None) {
		if (std::shared_ptr<const ImageCodec> codec = ImageCodecs::find(compression)) {
			std::optional<Bytes> encoded = codec->encode(geometry, packed, q);
			if (encoded && (isLossy(compression) || encoded->size() < packed.size())) {
				return CompressedImage(geometry, compression, q, std::make_shared<const Bytes>(std::move(*encoded)));
			}
		}
	}
	return CompressedImage(geometry, Compression::None, q, std::make_shared<const Bytes>(std::move(packed)));
}

std::optional<CompressedImage> CompressedImage::make(std::span<const std::uint8_t> pixels, std::size_t rowBytes, const ImageGeometry& geometry, Compression compression, float quality)
{
	const std::size_t packedRow = geometry.rowBytes();
	if (!geometry.valid() || rowBytes < packedRow) {
		return std::nullopt;
	}
	const std::size_t rows = static_cast<std::size_t>(geometry.height);
	if (pixels.size() < rowBytes * (rows - 1) + packedRow) {
		return std::nullopt;
	}
	Bytes packed(geometry.byteCount());
	for (std::size_t y = 0; y < rows; ++y) {
		std::memcpy(packed.data() + y * packedRow, pixels.data() + y * rowBytes, packedRow);
	}
	return fromPacked(std::move(packed), geometry, compression, quality);
}

std::optional<CompressedImage> CompressedImage::make(const ImageView& view, Compression compression, float quality)
{
	const ImageGeometry geometry{view.desc.bounds.width(), view.desc.bounds.height(), view.desc.depth, view.desc.components};
	if (!view.valid() || !geometry.valid()) {
		return std::nullopt;
	}
	const std::size_t packedRow = geometry.rowBytes();
	if (static_cast<std::size_t>(view.rowBytes < 0 ? -view.rowBytes : view.rowBytes) < packedRow) {
		return std::nullopt;
	}
	Bytes packed(geometry.byteCount());
	for (int y = 0; y < geometry.height; ++y) {
		std::memcpy(packed.data() + static_cast<std::size_t>(y) * packedRow, view.data + static_cast<std::ptrdiff_t>(y) * view.rowBytes, packedRow);
	}
	return fromPacked(std::move(packed), geometry, compression, quality);
}

std::optional<Bytes> CompressedImage::pixels() const
{
	if (compression_ == Compression::None) {
		return *payload_;
	}
	std::shared_ptr<const ImageCodec> codec = ImageCodecs::find(compression_);
	if (!codec) {
		return std::nullopt;
	}
	std::optional<Bytes> decoded = codec->decode(geometry_, *payload_);
	if (!decoded || decoded->size() != geometry_.byteCount()) {
		return std::nullopt;
	}
	return decoded;
}

std::optional<ImageBuffer> CompressedImage::toImage() const
{
	std::optional<Bytes> packed = pixels();
	if (!packed) {
		return std::nullopt;
	}
	ImageDesc desc;
	desc.bounds = RectI{0, 0, geometry_.width, geometry_.height};
	desc.regionOfDefinition = desc.bounds;
	desc.depth = geometry_.depth;
	desc.components = geometry_.components;
	ImageBuffer image(desc);
	const std::size_t packedRow = geometry_.rowBytes();
	for (int y = 0; y < geometry_.height; ++y) {
		std::memcpy(image.bytes().data() + static_cast<std::size_t>(y) * image.rowBytes(), packed->data() + static_cast<std::size_t>(y) * packedRow, packedRow);
	}
	return image;
}

std::optional<CompressedImage> CompressedImage::converted(BitDepth depth, Components components, Compression compression, float quality) const
{
	if (!validLayout(depth, components)) {
		return std::nullopt;
	}
	std::optional<Bytes> source = pixels();
	if (!source) {
		return std::nullopt;
	}
	const ImageGeometry target{geometry_.width, geometry_.height, depth, components};
	if (depth == geometry_.depth && components == geometry_.components) {
		return fromPacked(std::move(*source), target, compression, quality);
	}
	const std::size_t count = static_cast<std::size_t>(geometry_.width) * static_cast<std::size_t>(geometry_.height);
	const std::size_t sourceBytes = geometry_.pixelBytes();
	const std::size_t targetBytes = target.pixelBytes();
	Bytes out(target.byteCount());
	for (std::size_t i = 0; i < count; ++i) {
		float rgba[4] = {0, 0, 0, 1};
		readPixel(source->data() + i * sourceBytes, geometry_.depth, geometry_.components, rgba);
		writePixel(out.data() + i * targetBytes, depth, components, geometry_.components, rgba);
	}
	return fromPacked(std::move(out), target, compression, quality);
}

Bytes CompressedImage::encode() const
{
	Bytes out;
	ByteWriter w(out);
	w.raw(kMagic);
	w.u8(kCodecVersion);
	w.i32(geometry_.width);
	w.i32(geometry_.height);
	w.u8(static_cast<std::uint8_t>(geometry_.depth));
	w.u8(static_cast<std::uint8_t>(geometry_.components));
	w.u8(static_cast<std::uint8_t>(compression_));
	w.f64(quality_);
	w.bytes(*payload_);
	return out;
}

std::optional<CompressedImage> CompressedImage::decode(std::span<const std::uint8_t> data)
{
	ByteReader r(data);
	std::uint8_t version = 0;
	ImageGeometry geometry;
	std::uint8_t depth = 0;
	std::uint8_t components = 0;
	std::uint8_t compression = 0;
	double quality = 0;
	Bytes payload;
	if (!r.magic(kMagic) || !r.u8(version) || version != kCodecVersion || !r.i32(geometry.width) || !r.i32(geometry.height) || !r.u8(depth) || !r.u8(components) || !r.u8(compression) || !r.f64(quality) || !r.bytes(payload)) {
		return std::nullopt;
	}
	geometry.depth = static_cast<BitDepth>(depth);
	geometry.components = static_cast<Components>(components);
	if (depth > static_cast<std::uint8_t>(BitDepth::Float) || components > static_cast<std::uint8_t>(Components::XY) || compression > static_cast<std::uint8_t>(Compression::AVIF) || !geometry.valid()) {
		return std::nullopt;
	}
	const auto codec = static_cast<Compression>(compression);
	if (codec == Compression::None && payload.size() != geometry.byteCount()) {
		return std::nullopt;
	}
	return CompressedImage(geometry, codec, static_cast<float>(std::clamp(quality, 0.0, 1.0)), std::make_shared<const Bytes>(std::move(payload)));
}

bool CompressedImage::operator==(const CompressedImage& other) const
{
	if (geometry_ != other.geometry_) {
		return false;
	}
	if (payload_ == other.payload_) {
		return true;
	}
	std::optional<Bytes> a = pixels();
	std::optional<Bytes> b = other.pixels();
	return a && b && *a == *b;
}

OFXGRIP_NAMESPACE_END
