// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/ImageCompression.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <string>

using namespace ofxgrip;

namespace {

Bytes bytesOf(std::string_view s)
{
	return Bytes(s.begin(), s.end());
}

Bytes randomBytes(std::size_t n, unsigned seed)
{
	std::mt19937 rng(seed);
	Bytes out(n);
	for (std::uint8_t& b : out) {
		b = static_cast<std::uint8_t>(rng());
	}
	return out;
}

/*! Text-like data: words from a small vocabulary, so LZ4 finds matches of many lengths. */
Bytes wordyBytes(std::size_t n, unsigned seed)
{
	static const char* const words[] = {"frame ", "render ", "clip ", "Source ", "Output ", "parameter ", "OfxGrip ", "x"};
	std::mt19937 rng(seed);
	std::string s;
	while (s.size() < n) {
		s += words[rng() % 8];
	}
	s.resize(n);
	return bytesOf(s);
}

/*! A stand-in for a registered lossless codec. */
class FakeLosslessCodec final : public ImageCodec {
public:
	explicit FakeLosslessCodec(Compression c) : compression_(c) {}
	Compression compression() const noexcept override { return compression_; }
	std::optional<Bytes> encode(const ImageGeometry&, std::span<const std::uint8_t> pixels, float) const override { return lz4Compress(pixels); }
	std::optional<Bytes> decode(const ImageGeometry& g, std::span<const std::uint8_t> payload) const override { return lz4Decompress(payload, g.byteCount()); }

private:
	Compression compression_;
};

}  // namespace

TEST(ImageCompression, NamesTheCodecsAndTheLossyOnes)
{
	EXPECT_EQ(toString(Compression::None), "none");
	EXPECT_EQ(toString(Compression::LZ4), "lz4");
	EXPECT_EQ(toString(Compression::AVIF), "avif");
	EXPECT_EQ(toString(static_cast<Compression>(99)), "unknown");
	EXPECT_FALSE(isLossy(Compression::LZ4));
	EXPECT_FALSE(isLossy(Compression::LZMA));
	EXPECT_TRUE(isLossy(Compression::JPEG));
	EXPECT_TRUE(isLossy(Compression::HEIC));
	EXPECT_TRUE(isLossy(Compression::AVIF));
	EXPECT_EQ(static_cast<int>(Compression::LZ4), 2);
	EXPECT_EQ(static_cast<int>(Compression::AVIF), 7);
}

TEST(ImageCompression, Lz4DecodesABlockWrittenFromTheSpecification)
{
	// Three literals, an 8-byte match at offset 3 that overlaps its own output, five last literals.
	const Bytes block = {0x34, 'a', 'b', 'c', 0x03, 0x00, 0x50, 'h', 'e', 'l', 'l', 'o'};
	std::optional<Bytes> out = lz4Decompress(block, 16);
	ASSERT_TRUE(out.has_value());
	EXPECT_EQ(std::string(out->begin(), out->end()), "abcabcabcabhello");
	EXPECT_FALSE(lz4Decompress(block, 15).has_value());
	EXPECT_FALSE(lz4Decompress(block, 17).has_value());
}

TEST(ImageCompression, Lz4RoundTripsDataOfEveryShape)
{
	std::vector<Bytes> inputs;
	inputs.push_back(Bytes(13, 'a'));
	inputs.push_back(Bytes(100000, 0));
	inputs.push_back(wordyBytes(300, 1));
	inputs.push_back(wordyBytes(200000, 2));
	// Long literal runs between matches, so the length extensions pass 15 and 270.
	Bytes mixed = randomBytes(600, 3);
	Bytes repeat(700, 'z');
	mixed.insert(mixed.end(), repeat.begin(), repeat.end());
	Bytes tail = randomBytes(40, 4);
	mixed.insert(mixed.end(), tail.begin(), tail.end());
	inputs.push_back(mixed);
	for (const Bytes& input : inputs) {
		std::optional<Bytes> block = lz4Compress(input);
		ASSERT_TRUE(block.has_value()) << input.size();
		EXPECT_LT(block->size(), input.size());
		std::optional<Bytes> restored = lz4Decompress(*block, input.size());
		ASSERT_TRUE(restored.has_value()) << input.size();
		EXPECT_EQ(*restored, input);
	}
}

TEST(ImageCompression, Lz4DeclinesDataItCannotShrink)
{
	EXPECT_FALSE(lz4Compress({}).has_value());
	EXPECT_FALSE(lz4Compress(bytesOf("short")).has_value());
	EXPECT_FALSE(lz4Compress(randomBytes(5000, 5)).has_value());
}

TEST(ImageCompression, Lz4RejectsMalformedBlocks)
{
	EXPECT_FALSE(lz4Decompress({}, 4).has_value());
	EXPECT_FALSE(lz4Decompress(bytesOf("x"), 0).has_value());
	// Offset 0, an offset before the output starts, a truncated offset, a truncated literal run.
	EXPECT_FALSE(lz4Decompress(Bytes{0x10, 'a', 0x00, 0x00, 0x00}, 6).has_value());
	EXPECT_FALSE(lz4Decompress(Bytes{0x10, 'a', 0x02, 0x00, 0x00}, 6).has_value());
	EXPECT_FALSE(lz4Decompress(Bytes{0x10, 'a', 0x01}, 6).has_value());
	EXPECT_FALSE(lz4Decompress(Bytes{0x50, 'a', 'b'}, 5).has_value());
	// A length extension that runs off the end, and one that claims more than the output.
	EXPECT_FALSE(lz4Decompress(Bytes{0xF0, 0xFF}, 300).has_value());
	EXPECT_FALSE(lz4Decompress(Bytes{0xF0, 0xFF, 0xFF, 0x00}, 100).has_value());
	// A match longer than the room left.
	EXPECT_FALSE(lz4Decompress(Bytes{0x1F, 'a', 0x01, 0x00, 0x10, 0x00}, 10).has_value());
}

TEST(ImageCompression, Lz4SurvivesArbitraryInput)
{
	for (unsigned seed = 0; seed < 400; ++seed) {
		const Bytes noise = randomBytes(1 + seed % 97, seed);
		std::optional<Bytes> out = lz4Decompress(noise, 1 + seed % 300);
		if (out) {
			EXPECT_EQ(out->size(), 1 + seed % 300);
		}
	}
}

TEST(ImageCompression, TheEnvelopeWrapsOnlyWhatShrinks)
{
	const Bytes text = wordyBytes(10000, 6);
	const Bytes wrapped = envelopeCompress(text, Compression::LZ4);
	ASSERT_LT(wrapped.size(), text.size());
	EXPECT_EQ(std::string(wrapped.begin(), wrapped.begin() + 4), "OGz1");
	Bytes restored;
	ASSERT_TRUE(envelopeDecompress(wrapped, restored).ok());
	EXPECT_EQ(restored, text);

	// Short, incompressible, lossy, and uncompressed requests stay as they are.
	EXPECT_EQ(envelopeCompress(text, Compression::LZ4, text.size() + 1), text);
	const Bytes noise = randomBytes(10000, 7);
	EXPECT_EQ(envelopeCompress(noise, Compression::LZ4), noise);
	EXPECT_EQ(envelopeCompress(text, Compression::JPEG), text);
	EXPECT_EQ(envelopeCompress(text, Compression::None), text);
	if (!ImageCodecs::isAvailable(Compression::LZMA)) {
		EXPECT_EQ(envelopeCompress(text, Compression::LZMA), text);
	}

	// Data without the signature passes through, the state blob prefix included.
	const Bytes state = bytesOf("OGST1:abc");
	ASSERT_TRUE(envelopeDecompress(state, restored).ok());
	EXPECT_EQ(restored, state);
}

TEST(ImageCompression, ACorruptEnvelopeIsAnError)
{
	const Bytes text = wordyBytes(10000, 8);
	Bytes wrapped = envelopeCompress(text, Compression::LZ4);
	Bytes out;
	Bytes badVersion = wrapped;
	badVersion[4] = 9;
	EXPECT_EQ(envelopeDecompress(badVersion, out).code(), ErrorCode::Codec);
	Bytes truncated(wrapped.begin(), wrapped.end() - 10);
	EXPECT_EQ(envelopeDecompress(truncated, out).code(), ErrorCode::Codec);
	Bytes wrongLength = wrapped;
	wrongLength[6] ^= 1;
	EXPECT_EQ(envelopeDecompress(wrongLength, out).code(), ErrorCode::Codec);
	Bytes otherCodec = wrapped;
	otherCodec[5] = static_cast<std::uint8_t>(Compression::JPEG);
	EXPECT_EQ(envelopeDecompress(otherCodec, out).code(), ErrorCode::Unsupported);
}

TEST(ImageCompression, ARegisteredCodecServesTheEnvelopeAndCanBeRemoved)
{
	EXPECT_TRUE(ImageCodecs::isAvailable(Compression::None));
	EXPECT_TRUE(ImageCodecs::isAvailable(Compression::LZ4));
	EXPECT_EQ(ImageCodecs::find(Compression::None), nullptr);
	// The system's own zlib codec where the system has one, otherwise none.
	const std::shared_ptr<const ImageCodec> system = ImageCodecs::find(Compression::Zlib);

	ImageCodecs::add(std::make_shared<FakeLosslessCodec>(Compression::Zlib));
	ASSERT_NE(dynamic_cast<const FakeLosslessCodec*>(ImageCodecs::find(Compression::Zlib).get()), nullptr);
	const Bytes text = wordyBytes(10000, 9);
	const Bytes wrapped = envelopeCompress(text, Compression::Zlib);
	ASSERT_LT(wrapped.size(), text.size());
	EXPECT_EQ(wrapped[5], static_cast<std::uint8_t>(Compression::Zlib));
	Bytes restored;
	ASSERT_TRUE(envelopeDecompress(wrapped, restored).ok());
	EXPECT_EQ(restored, text);

	ImageCodecs::remove(Compression::Zlib);
	EXPECT_EQ(ImageCodecs::isAvailable(Compression::Zlib), system != nullptr);
	EXPECT_EQ(dynamic_cast<const FakeLosslessCodec*>(ImageCodecs::find(Compression::Zlib).get()), nullptr);
	if (system == nullptr) {
		EXPECT_EQ(envelopeDecompress(wrapped, restored).code(), ErrorCode::Unsupported);
	}

	// A codec can replace the built-in LZ4, and removing it brings the built-in back.
	const std::shared_ptr<const ImageCodec> builtIn = ImageCodecs::find(Compression::LZ4);
	ImageCodecs::add(std::make_shared<FakeLosslessCodec>(Compression::LZ4));
	EXPECT_NE(ImageCodecs::find(Compression::LZ4), builtIn);
	ImageCodecs::remove(Compression::LZ4);
	ASSERT_NE(ImageCodecs::find(Compression::LZ4), nullptr);
	EXPECT_EQ(dynamic_cast<const FakeLosslessCodec*>(ImageCodecs::find(Compression::LZ4).get()), nullptr);

	// Neither null nor `None` registers.
	ImageCodecs::add(nullptr);
	ImageCodecs::add(std::make_shared<FakeLosslessCodec>(Compression::None));
	EXPECT_EQ(ImageCodecs::find(Compression::None), nullptr);
}

#if defined(__APPLE__)
TEST(ImageCompression, TheMacProvidesLzfseZlibAndLzma)
{
	ImageGeometry geometry{64, 16, BitDepth::UInt16, Components::RGBA};
	Bytes pixels(geometry.byteCount());
	for (std::size_t i = 0; i < pixels.size(); ++i) {
		pixels[i] = static_cast<std::uint8_t>((i / 8) & 0xff);
	}
	const Bytes text = wordyBytes(10000, 10);
	for (Compression c : {Compression::LZFSE, Compression::Zlib, Compression::LZMA}) {
		const std::shared_ptr<const ImageCodec> codec = ImageCodecs::find(c);
		ASSERT_NE(codec, nullptr) << toString(c);
		const std::optional<Bytes> payload = codec->encode(geometry, pixels, 1.0f);
		ASSERT_TRUE(payload.has_value()) << toString(c);
		EXPECT_LT(payload->size(), pixels.size()) << toString(c);
		EXPECT_EQ(codec->decode(geometry, *payload), std::optional<Bytes>(pixels)) << toString(c);
		ImageGeometry larger = geometry;
		larger.height += 1;
		EXPECT_FALSE(codec->decode(larger, *payload).has_value()) << toString(c);
		const Bytes wrapped = envelopeCompress(text, c);
		ASSERT_LT(wrapped.size(), text.size()) << toString(c);
		Bytes restored;
		ASSERT_TRUE(envelopeDecompress(wrapped, restored).ok()) << toString(c);
		EXPECT_EQ(restored, text) << toString(c);
	}
}

TEST(ImageCompression, TheMacEncodesJpegHeicAndAvifInFxGripsEnvelope)
{
	ASSERT_TRUE(ImageCodecs::isAvailable(Compression::JPEG));
	for (Compression c : {Compression::JPEG, Compression::HEIC, Compression::AVIF}) {
		const std::shared_ptr<const ImageCodec> codec = ImageCodecs::find(c);
		if (codec == nullptr) {
			continue;
		}
		for (BitDepth depth : {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Float}) {
			for (Components components : {Components::RGBA, Components::RGB, Components::Alpha}) {
				const ImageGeometry geometry{32, 16, depth, components};
				Bytes pixels(geometry.byteCount());
				const std::size_t channels = componentCount(components);
				for (int y = 0; y < geometry.height; ++y) {
					for (int x = 0; x < geometry.width; ++x) {
						std::uint8_t* pixel = pixels.data() + (static_cast<std::size_t>(y * geometry.width + x)) * geometry.pixelBytes();
						for (std::size_t k = 0; k < channels; ++k) {
							const float value = channels == 1 || k == 3 ? 0.25f + 0.5f * static_cast<float>(y) / 15.0f : static_cast<float>(x + static_cast<int>(k) * 4) / 44.0f;
							writeComponent(pixel, depth, k, value);
						}
					}
				}
				const std::string what = std::string(toString(c)) + " " + std::string(toString(depth)) + " " + std::string(toString(components));
				const std::optional<Bytes> payload = codec->encode(geometry, pixels, 0.95f);
				ASSERT_TRUE(payload.has_value()) << what;
				// FxGrip's envelope is a binary property list.
				ASSERT_GE(payload->size(), 8u) << what;
				EXPECT_EQ(std::string(payload->begin(), payload->begin() + 8), "bplist00") << what;
				const std::optional<Bytes> decoded = codec->decode(geometry, *payload);
				ASSERT_TRUE(decoded.has_value()) << what;
				ASSERT_EQ(decoded->size(), pixels.size()) << what;
				float worst = 0;
				for (std::size_t i = 0; i < static_cast<std::size_t>(geometry.width * geometry.height); ++i) {
					for (std::size_t k = 0; k < channels; ++k) {
						const float a = readComponent(pixels.data() + i * geometry.pixelBytes(), depth, k);
						const float b = readComponent(decoded->data() + i * geometry.pixelBytes(), depth, k);
						worst = std::max(worst, std::abs(a - b));
					}
				}
				EXPECT_LT(worst, 0.06f) << what;
				ImageGeometry other = geometry;
				other.width += 1;
				EXPECT_FALSE(codec->decode(other, *payload).has_value()) << what;
			}
		}
	}
	const ImageGeometry geometry{4, 4, BitDepth::UInt8, Components::RGBA};
	const Bytes garbage(40, 7);
	EXPECT_FALSE(ImageCodecs::find(Compression::JPEG)->decode(geometry, garbage).has_value());
}
#endif
