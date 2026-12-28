// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/CompressedImage.hpp>

#include <gtest/gtest.h>

#include <cstring>
#include <optional>
#include <random>

using namespace ofxgrip;

namespace {

/*! A smooth gradient with a row stride wider than the pixels. */
ImageBuffer gradient(int width, int height, BitDepth depth, Components components)
{
	ImageDesc desc;
	desc.bounds = RectI{0, 0, width, height};
	desc.regionOfDefinition = desc.bounds;
	desc.depth = depth;
	desc.components = components;
	ImageBuffer image(desc);
	const ImageView v = image.view();
	for (int y = 0; y < height; ++y) {
		for (int x = 0; x < width; ++x) {
			std::uint8_t* p = v.pixel(x, y);
			for (std::size_t c = 0; c < componentCount(components); ++c) {
				writeComponent(p, depth, c, static_cast<float>(x + y + static_cast<int>(c) * 7) / static_cast<float>(width + height + 28));
			}
		}
	}
	return image;
}

ImageBuffer noise(int width, int height)
{
	ImageDesc desc;
	desc.bounds = RectI{0, 0, width, height};
	desc.depth = BitDepth::UInt8;
	desc.components = Components::RGBA;
	ImageBuffer image(desc);
	std::mt19937 rng(11);
	for (std::uint8_t& b : image.bytes()) {
		b = static_cast<std::uint8_t>(rng());
	}
	return image;
}

bool samePixels(const ImageView& a, const ImageView& b)
{
	if (a.desc.bounds.width() != b.desc.bounds.width() || a.desc.bounds.height() != b.desc.bounds.height() || a.desc.pixelBytes() != b.desc.pixelBytes()) {
		return false;
	}
	const std::size_t row = a.desc.minimumRowBytes();
	for (int y = 0; y < a.desc.bounds.height(); ++y) {
		if (std::memcmp(a.data + y * a.rowBytes, b.data + y * b.rowBytes, row) != 0) {
			return false;
		}
	}
	return true;
}

/*! A HEIC codec that cannot encode anything. */
class RefusingCodec final : public ImageCodec {
public:
	Compression compression() const noexcept override { return Compression::HEIC; }
	std::optional<Bytes> encode(const ImageGeometry&, std::span<const std::uint8_t>, float) const override { return std::nullopt; }
	std::optional<Bytes> decode(const ImageGeometry&, std::span<const std::uint8_t>) const override { return std::nullopt; }
};

/*! A stand-in for a registered lossy codec: keeps the top four bits of each byte. */
class FakeLossyCodec final : public ImageCodec {
public:
	Compression compression() const noexcept override { return Compression::JPEG; }
	std::optional<Bytes> encode(const ImageGeometry&, std::span<const std::uint8_t> pixels, float quality) const override
	{
		lastQuality = quality;
		Bytes out(pixels.begin(), pixels.end());
		for (std::uint8_t& b : out) {
			b = static_cast<std::uint8_t>(b & 0xF0);
		}
		return out;
	}
	std::optional<Bytes> decode(const ImageGeometry& g, std::span<const std::uint8_t> payload) const override
	{
		if (payload.size() != g.byteCount()) {
			return std::nullopt;
		}
		return Bytes(payload.begin(), payload.end());
	}
	mutable float lastQuality{-1};
};

}  // namespace

TEST(CompressedImage, LosslessRoundTripsEveryLayout)
{
	for (BitDepth depth : {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float}) {
		for (Components components : {Components::RGBA, Components::RGB, Components::Alpha}) {
			const ImageBuffer source = gradient(61, 37, depth, components);
			std::optional<CompressedImage> image = CompressedImage::make(source.view(), Compression::LZ4);
			ASSERT_TRUE(image.has_value());
			EXPECT_EQ(image->compression(), Compression::LZ4) << toString(depth) << " " << static_cast<int>(components);
			EXPECT_LT(image->payload().size(), image->uncompressedLength());
			EXPECT_EQ(image->width(), 61);
			EXPECT_EQ(image->height(), 37);
			EXPECT_EQ(image->depth(), depth);
			EXPECT_EQ(image->components(), components);
			EXPECT_EQ(image->rowBytes(), 61 * source.desc().pixelBytes());
			std::optional<ImageBuffer> back = image->toImage();
			ASSERT_TRUE(back.has_value());
			EXPECT_TRUE(samePixels(back->view(), source.view())) << toString(depth) << " " << static_cast<int>(components);
		}
	}
}

TEST(CompressedImage, StoresVerbatimWhatDoesNotShrinkOrHasNoCodec)
{
	const ImageBuffer random = noise(32, 32);
	std::optional<CompressedImage> image = CompressedImage::make(random.view(), Compression::LZ4);
	ASSERT_TRUE(image.has_value());
	EXPECT_EQ(image->compression(), Compression::None);
	EXPECT_EQ(image->payload().size(), image->uncompressedLength());

	// A codec that cannot encode the pixels, and no codec at all, store them verbatim.
	const ImageBuffer smooth = gradient(32, 32, BitDepth::Float, Components::RGBA);
	ImageCodecs::add(std::make_shared<RefusingCodec>());
	for (bool registered : {true, false}) {
		if (!registered) {
			ImageCodecs::remove(Compression::HEIC);
			if (ImageCodecs::isAvailable(Compression::HEIC)) {
				continue;
			}
		}
		image = CompressedImage::make(smooth.view(), Compression::HEIC);
		ASSERT_TRUE(image.has_value());
		EXPECT_EQ(image->compression(), Compression::None);
		std::optional<ImageBuffer> back = image->toImage();
		ASSERT_TRUE(back.has_value());
		EXPECT_TRUE(samePixels(back->view(), smooth.view()));
	}
}

TEST(CompressedImage, ReadsStridedAndBottomUpSources)
{
	const ImageBuffer source = gradient(20, 10, BitDepth::UInt16, Components::RGBA);
	const ImageView v = source.view();
	const ImageGeometry geometry{20, 10, BitDepth::UInt16, Components::RGBA};
	std::optional<CompressedImage> strided = CompressedImage::make(source.bytes(), source.rowBytes(), geometry, Compression::LZ4);
	ASSERT_TRUE(strided.has_value());
	std::optional<CompressedImage> fromView = CompressedImage::make(v, Compression::None);
	ASSERT_TRUE(fromView.has_value());
	EXPECT_EQ(*strided, *fromView);

	// A negative stride reads rows in memory order: row 0 is the bounds' first row.
	ImageView flipped = v;
	flipped.data = v.data + 9 * v.rowBytes;
	flipped.rowBytes = -v.rowBytes;
	std::optional<CompressedImage> reversed = CompressedImage::make(flipped, Compression::LZ4);
	ASSERT_TRUE(reversed.has_value());
	std::optional<Bytes> pixels = reversed->pixels();
	ASSERT_TRUE(pixels.has_value());
	EXPECT_EQ(std::memcmp(pixels->data(), v.data + 9 * v.rowBytes, reversed->rowBytes()), 0);

	EXPECT_FALSE(CompressedImage::make(source.bytes(), 10, geometry, Compression::LZ4).has_value());
	EXPECT_FALSE(CompressedImage::make(std::span<const std::uint8_t>(source.bytes()).first(100), source.rowBytes(), geometry, Compression::LZ4).has_value());
	EXPECT_FALSE(CompressedImage::make(source.bytes(), source.rowBytes(), ImageGeometry{0, 10, BitDepth::UInt8, Components::RGBA}, Compression::LZ4).has_value());
	EXPECT_FALSE(CompressedImage::make(ImageView{}, Compression::LZ4).has_value());
}

TEST(CompressedImage, ConvertsBetweenLayouts)
{
	ImageDesc desc;
	desc.bounds = RectI{0, 0, 2, 1};
	desc.depth = BitDepth::Float;
	desc.components = Components::RGBA;
	ImageBuffer source(desc);
	const float values[8] = {1.0f, 0.5f, 0.25f, 0.75f, 2.0f, -1.0f, 0.0f, 1.0f};
	std::memcpy(source.bytes().data(), values, sizeof values);
	std::optional<CompressedImage> image = CompressedImage::make(source.view(), Compression::None);
	ASSERT_TRUE(image.has_value());

	std::optional<CompressedImage> bytes = image->converted(BitDepth::UInt8, Components::RGBA, Compression::LZ4);
	ASSERT_TRUE(bytes.has_value());
	std::optional<Bytes> b = bytes->pixels();
	ASSERT_TRUE(b.has_value());
	EXPECT_EQ(*b, (Bytes{255, 128, 64, 191, 255, 0, 0, 255}));

	std::optional<CompressedImage> half = image->converted(BitDepth::Half, Components::RGB, Compression::None);
	ASSERT_TRUE(half.has_value());
	std::optional<ImageBuffer> h = half->toImage();
	ASSERT_TRUE(h.has_value());
	EXPECT_FLOAT_EQ(readComponent(h->view().pixel(1, 0), BitDepth::Half, 0), 2.0f);
	EXPECT_FLOAT_EQ(readComponent(h->view().pixel(1, 0), BitDepth::Half, 1), -1.0f);

	std::optional<CompressedImage> matte = image->converted(BitDepth::Float, Components::Alpha, Compression::None);
	ASSERT_TRUE(matte.has_value());
	std::optional<ImageBuffer> m = matte->toImage();
	ASSERT_TRUE(m.has_value());
	EXPECT_FLOAT_EQ(readComponent(m->view().pixel(0, 0), BitDepth::Float, 0), 0.75f);

	std::optional<CompressedImage> rgb = image->converted(BitDepth::Float, Components::RGB, Compression::None);
	ASSERT_TRUE(rgb.has_value());
	std::optional<CompressedImage> luma = rgb->converted(BitDepth::Float, Components::Alpha, Compression::None);
	ASSERT_TRUE(luma.has_value());
	std::optional<ImageBuffer> l = luma->toImage();
	ASSERT_TRUE(l.has_value());
	EXPECT_NEAR(readComponent(l->view().pixel(0, 0), BitDepth::Float, 0), 0.2126f + 0.7152f * 0.5f + 0.0722f * 0.25f, 1e-6);
	std::optional<CompressedImage> opaque = rgb->converted(BitDepth::Float, Components::RGBA, Compression::None);
	ASSERT_TRUE(opaque.has_value());
	std::optional<ImageBuffer> o = opaque->toImage();
	ASSERT_TRUE(o.has_value());
	EXPECT_FLOAT_EQ(readComponent(o->view().pixel(0, 0), BitDepth::Float, 3), 1.0f);

	std::optional<CompressedImage> spread = matte->converted(BitDepth::Float, Components::RGBA, Compression::None);
	ASSERT_TRUE(spread.has_value());
	std::optional<ImageBuffer> s = spread->toImage();
	ASSERT_TRUE(s.has_value());
	for (std::size_t c = 0; c < 4; ++c) {
		EXPECT_FLOAT_EQ(readComponent(s->view().pixel(0, 0), BitDepth::Float, c), 0.75f);
	}

	std::optional<CompressedImage> same = image->converted(BitDepth::Float, Components::RGBA, Compression::LZ4);
	ASSERT_TRUE(same.has_value());
	EXPECT_EQ(*same, *image);
	EXPECT_FALSE(image->converted(BitDepth::None, Components::RGBA, Compression::None).has_value());
}

TEST(CompressedImage, SerializesAndRejectsMalformedInput)
{
	const ImageBuffer source = gradient(40, 30, BitDepth::Half, Components::RGBA);
	std::optional<CompressedImage> image = CompressedImage::make(source.view(), Compression::LZ4, 0.3f);
	ASSERT_TRUE(image.has_value());
	const Bytes encoded = image->encode();
	std::optional<CompressedImage> restored = CompressedImage::decode(encoded);
	ASSERT_TRUE(restored.has_value());
	EXPECT_EQ(restored->compression(), Compression::LZ4);
	EXPECT_FLOAT_EQ(restored->quality(), 0.3f);
	EXPECT_EQ(restored->geometry(), image->geometry());
	EXPECT_TRUE(std::equal(restored->payload().begin(), restored->payload().end(), image->payload().begin(), image->payload().end()));
	EXPECT_EQ(*restored, *image);

	for (std::size_t n = 0; n < encoded.size(); n += 7) {
		EXPECT_FALSE(CompressedImage::decode(std::span<const std::uint8_t>(encoded).first(n)).has_value()) << n;
	}
	Bytes badMagic = encoded;
	badMagic[0] = 'X';
	EXPECT_FALSE(CompressedImage::decode(badMagic).has_value());
	Bytes badDepth = encoded;
	badDepth[13] = 9;
	EXPECT_FALSE(CompressedImage::decode(badDepth).has_value());
	Bytes badCodec = encoded;
	badCodec[15] = 40;
	EXPECT_FALSE(CompressedImage::decode(badCodec).has_value());

	// A verbatim payload must hold exactly the pixels.
	std::optional<CompressedImage> raw = CompressedImage::make(source.view(), Compression::None);
	ASSERT_TRUE(raw.has_value());
	Bytes rawEncoded = raw->encode();
	rawEncoded.pop_back();
	rawEncoded[16 + 8] = static_cast<std::uint8_t>(rawEncoded[16 + 8] - 1);
	EXPECT_FALSE(CompressedImage::decode(rawEncoded).has_value());

	// A damaged compressed payload decodes to nothing.
	Bytes damaged = encoded;
	damaged[encoded.size() - 3] ^= 0x5A;
	damaged[encoded.size() - 20] ^= 0x5A;
	std::optional<CompressedImage> broken = CompressedImage::decode(damaged);
	ASSERT_TRUE(broken.has_value());
	std::optional<Bytes> pixels = broken->pixels();
	if (pixels) {
		EXPECT_NE(*pixels, *image->pixels());
	}
}

TEST(CompressedImage, ARegisteredLossyCodecGetsTheQuality)
{
	auto codec = std::make_shared<FakeLossyCodec>();
	ImageCodecs::add(codec);
	const ImageBuffer source = gradient(16, 16, BitDepth::UInt8, Components::RGBA);
	std::optional<CompressedImage> image = CompressedImage::make(source.view(), Compression::JPEG, 1.7f);
	ASSERT_TRUE(image.has_value());
	// A lossy payload is kept even when it is not smaller.
	EXPECT_EQ(image->compression(), Compression::JPEG);
	EXPECT_FLOAT_EQ(image->quality(), 1.0f);
	EXPECT_FLOAT_EQ(codec->lastQuality, 1.0f);
	std::optional<Bytes> pixels = image->pixels();
	ASSERT_TRUE(pixels.has_value());
	for (std::uint8_t b : *pixels) {
		EXPECT_EQ(b & 0x0F, 0);
	}
	std::optional<CompressedImage> lossless = CompressedImage::make(source.view(), Compression::LZ4);
	ASSERT_TRUE(lossless.has_value());
	EXPECT_FALSE(*image == *lossless);

	ImageCodecs::remove(Compression::JPEG);
	EXPECT_FALSE(image->pixels().has_value());
	EXPECT_FALSE(image->toImage().has_value());
	EXPECT_FALSE(image->converted(BitDepth::Float, Components::RGBA, Compression::None).has_value());
	EXPECT_FALSE(*image == *lossless);
}

TEST(CompressedImage, CopiesShareTheStoredBytes)
{
	const ImageBuffer source = gradient(64, 64, BitDepth::Float, Components::RGBA);
	std::optional<CompressedImage> image = CompressedImage::make(source.view(), Compression::LZ4);
	ASSERT_TRUE(image.has_value());
	const CompressedImage copy = *image;
	EXPECT_EQ(copy.payload().data(), image->payload().data());
	EXPECT_EQ(copy, *image);
}

TEST(CompressedImage, AnImageOfEveryDepthDecodesFromItsBytes)
{
	for (const BitDepth depth : {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float}) {
		ImageDesc desc;
		desc.bounds = desc.regionOfDefinition = {0, 0, 4, 2};
		desc.depth = depth;
		const std::optional<CompressedImage> made = CompressedImage::make(ImageBuffer(desc).view(), Compression::LZ4);
		ASSERT_TRUE(made.has_value()) << toString(depth);
		EXPECT_TRUE(CompressedImage::decode(made->encode()).has_value()) << toString(depth);
	}
}

TEST(CompressedImage, AnImageLargerThanTheAddressSpaceIsRefused)
{
	ImageDesc desc;
	desc.bounds = desc.regionOfDefinition = {0, 0, 1, 1};
	const std::optional<CompressedImage> made = CompressedImage::make(ImageBuffer(desc).view(), Compression::None);
	ASSERT_TRUE(made.has_value());
	Bytes bytes = made->encode();
	// The width and the height follow the signature and the version. 2^30 by 2^30 pixels of 16 bytes
	// are 0 bytes in 64 bits, which is the length of an empty payload.
	for (const std::size_t place : {std::size_t{5}, std::size_t{9}}) {
		bytes[place] = 0;
		bytes[place + 3] = 0x40;
	}
	constexpr std::size_t kPayloadLength = 24;
	ASSERT_EQ(bytes[kPayloadLength], 16);
	bytes[kPayloadLength] = 0;
	bytes.resize(bytes.size() - 16);
	EXPECT_FALSE(CompressedImage::decode(bytes).has_value());
}

TEST(CompressedImage, TwoComponentsKeepTheirValuesInALossyCodec)
{
	ImageGeometry geometry;
	geometry.width = geometry.height = 32;
	geometry.components = Components::XY;
	geometry.depth = BitDepth::UInt8;
	Bytes pixels(geometry.byteCount());
	for (std::size_t i = 0; i < pixels.size(); i += 2) {
		pixels[i] = 200;
		pixels[i + 1] = 50;
	}
	for (const Compression compression : {Compression::LZ4, Compression::JPEG, Compression::HEIC}) {
		const std::optional<CompressedImage> made = CompressedImage::make(pixels, geometry.rowBytes(), geometry, compression);
		ASSERT_TRUE(made.has_value()) << toString(compression);
		EXPECT_EQ(made->pixels(), pixels) << toString(compression);
	}
}
