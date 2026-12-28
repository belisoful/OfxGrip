// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/ImageCompression.hpp>
#include <ofxgrip/core/Plist.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <string>
#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#endif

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

TEST(ImageCompression, ZlibAndLzmaEnvelopesFromTheMacDecodeWhereverTheCodecExists)
{
	std::string text;
	for (int i = 0; i < 12; ++i) {
		text += "OfxGrip state " + std::to_string(i % 4) + "; ";
	}
	const Bytes expected(text.begin(), text.end());
	// envelopeCompress(text, codec, 0) on macOS 26 with the Compression library.
	const Bytes zlib{0x4f, 0x47, 0x7a, 0x31, 0x01, 0x03, 0xcc, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf3, 0x17, 0x17, 0x3a, 0xaf, 0xfd, 0x9d, 0x7d, 0x43, 0x30, 0xe3, 0x5b, 0xe1, 0x8f, 0xbb, 0x05, 0xb8, 0x9f, 0xea, 0xa3, 0x08, 0x08, 0x72, 0xa1, 0x09, 0x08, 0x71, 0xa2, 0x09, 0x08, 0x73, 0xa0, 0x09, 0x0c, 0x9c, 0x19, 0x00};
	const Bytes lzma{0x4f, 0x47, 0x7a, 0x31, 0x01, 0x04, 0xcc, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0xfd, 0x37, 0x7a, 0x58, 0x5a, 0x00, 0x00, 0x00, 0xff, 0x12, 0xd9, 0x41, 0x03, 0xc0, 0x2e, 0xcc, 0x01, 0x21, 0x01, 0x16, 0x00, 0x00, 0x00, 0x00, 0xe1, 0x78, 0x19, 0x23, 0xe0, 0x00, 0xcb, 0x00, 0x26, 0x5d, 0x00, 0x27, 0x85, 0xbe, 0x4c, 0x8e, 0x40, 0xb2, 0x8a, 0x8c, 0xca, 0x81, 0x02, 0x09, 0x4f, 0x2d, 0x41, 0x8c, 0x50, 0xe5, 0x8c, 0xe8, 0x48, 0x37, 0xaa, 0xf7, 0xa5, 0xdf, 0xde, 0x94, 0xc4, 0x83, 0xba, 0x37, 0x3d, 0x75, 0xd2, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x3e, 0xcc, 0x01, 0x00, 0x00, 0x00, 0xbf, 0xd0, 0x7c, 0x69, 0xa8, 0x00, 0x0a, 0xfc, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x59, 0x5a};
	int checked = 0;
	for (const auto& [compression, wrapped] : {std::pair{Compression::Zlib, zlib}, std::pair{Compression::LZMA, lzma}}) {
		if (!ImageCodecs::isAvailable(compression)) {
			continue;
		}
		++checked;
		Bytes restored;
		ASSERT_TRUE(envelopeDecompress(wrapped, restored).ok()) << toString(compression);
		EXPECT_EQ(restored, expected) << toString(compression);
		// This system's own envelope decodes too.
		const Bytes own = envelopeCompress(expected, compression, 0);
		ASSERT_LT(own.size(), expected.size()) << toString(compression);
		ASSERT_TRUE(envelopeDecompress(own, restored).ok()) << toString(compression);
		EXPECT_EQ(restored, expected) << toString(compression);
	}
#if defined(__APPLE__)
	EXPECT_EQ(checked, 2);
#endif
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

TEST(ImageCompression, TheMacDecodesAJpegPayloadWindowsWrote)
{
	// The Imaging Component's encoding of an 8x4 UInt8 RGBA image at quality 0.95, where pixel
	// (x, y) is R = x * 32, G = y * 64, B = 128, A = 255 - y * 32. 4:2:0 chroma on these steep
	// ramps puts errors of up to 30 levels (0.118) in the payload itself.
	const char* const text =
	    "YnBsaXN0MDDTAQIDBAUGUWRRY1FhEAhPEQKv/9j/4AAQSkZJRgABAQEAAAAAAAD/2wBDAAIBAQEBAQIBAQECAgICAgQDAgICAgUE"
	    "BAMEBgUGBgYFBgYGBwkIBgcJBwYGCAsICQoKCgoKBggLDAsKDAkKCgr/2wBDAQICAgICAgUDAwUKBwYHCgoKCgoKCgoKCgoKCgoK"
	    "CgoKCgoKCgoKCgoKCgoKCgoKCgoKCgoKCgoKCgoKCgoKCgr/wAARCAAEAAgDASIAAhEBAxEB/8QAHwAAAQUBAQEBAQEAAAAAAAAA"
	    "AAECAwQFBgcICQoL/8QAtRAAAgEDAwIEAwUFBAQAAAF9AQIDAAQRBRIhMUEGE1FhByJxFDKBkaEII0KxwRVS0fAkM2JyggkKFhcY"
	    "GRolJicoKSo0NTY3ODk6Q0RFRkdISUpTVFVWV1hZWmNkZWZnaGlqc3R1dnd4eXqDhIWGh4iJipKTlJWWl5iZmqKjpKWmp6ipqrKz"
	    "tLW2t7i5usLDxMXGx8jJytLT1NXW19jZ2uHi4+Tl5ufo6erx8vP09fb3+Pn6/8QAHwEAAwEBAQEBAQEBAQAAAAAAAAECAwQFBgcI"
	    "CQoL/8QAtREAAgECBAQDBAcFBAQAAQJ3AAECAxEEBSExBhJBUQdhcRMiMoEIFEKRobHBCSMzUvAVYnLRChYkNOEl8RcYGRomJygp"
	    "KjU2Nzg5OkNERUZHSElKU1RVVldYWVpjZGVmZ2hpanN0dXZ3eHl6goOEhYaHiImKkpOUlZaXmJmaoqOkpaanqKmqsrO0tba3uLm6"
	    "wsPExcbHyMnK0tPU1dbX2Nna4uPk5ebn6Onq8vP09fb3+Pn6/9oADAMBAAIRAxEAPwDS/ZQ/4J2/ssf6Mf8AhA/7v8S//E0UUV8f"
	    "xZn2ef2xP/aqn/gcu/qfa/R74m4k/wCIb4f/AG2r/wCDJ9l/eP/ZTxEBXP/Y/+AAEEpGSUYAAQEBAAAAAAAA/9sAQwACAQEBAQEC"
	    "AQEBAgICAgIEAwICAgIFBAQDBAYFBgYGBQYGBgcJCAYHCQcGBggLCAkKCgoKCgYICwwLCgwJCgoK/8AACwgABAAIAQERAP/EAB8A"
	    "AAEFAQEBAQEBAAAAAAAAAAABAgMEBQYHCAkKC//EALUQAAIBAwMCBAMFBQQEAAABfQECAwAEEQUSITFBBhNRYQcicRQygZGhCCNC"
	    "scEVUtHwJDNicoIJChYXGBkaJSYnKCkqNDU2Nzg5OkNERUZHSElKU1RVVldYWVpjZGVmZ2hpanN0dXZ3eHl6g4SFhoeIiYqSk5SV"
	    "lpeYmZqio6Slpqeoqaqys7S1tre4ubrCw8TFxsfIycrS09TV1tfY2drh4uPk5ebn6Onq8fLz9PX29/j5+v/aAAgBAQAAPwD7c/4b"
	    "q/aP/wChz/8AHW/+Kr//2QAIAA8AEQATABUAFwLKAAAAAAAAAgEAAAAAAAAABwAAAAAAAAAAAAAAAAAABCo=";
	Bytes payload;
	ASSERT_TRUE(base64Decode(text, payload));
	ASSERT_EQ(payload.size(), 1112u);
	EXPECT_EQ(std::string(payload.begin(), payload.begin() + 8), "bplist00");
	const ImageGeometry geometry{8, 4, BitDepth::UInt8, Components::RGBA};
	const std::optional<Bytes> decoded = ImageCodecs::find(Compression::JPEG)->decode(geometry, payload);
	ASSERT_TRUE(decoded.has_value());
	for (int y = 0; y < geometry.height; ++y) {
		for (int x = 0; x < geometry.width; ++x) {
			const std::uint8_t* pixel = decoded->data() + static_cast<std::size_t>(y * geometry.width + x) * geometry.pixelBytes();
			const int values[4] = {x * 32, y * 64, 128, 255 - y * 32};
			for (std::size_t k = 0; k < 4; ++k) {
				EXPECT_NEAR(readComponent(pixel, BitDepth::UInt8, k), static_cast<float>(values[k]) / 255.0f, 0.125f) << "at " << x << "," << y << " channel " << k;
			}
		}
	}
}
#endif

#if defined(_WIN32)
TEST(ImageCompression, WindowsEncodesJpegAndHeicInFxGripsEnvelope)
{
	ASSERT_TRUE(ImageCodecs::isAvailable(Compression::JPEG));
	ASSERT_TRUE(ImageCodecs::isAvailable(Compression::HEIC));
	EXPECT_FALSE(ImageCodecs::isAvailable(Compression::AVIF));
	struct Case {
		Compression compression;
		BitDepth depth;
		Components components;
	};
	std::vector<Case> cases;
	for (BitDepth depth : {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Float}) {
		for (Components components : {Components::RGBA, Components::RGB, Components::Alpha}) {
			cases.push_back({Compression::JPEG, depth, components});
		}
	}
	// Each HEIF container brings up the HEVC encoder, which takes most of a second.
	cases.push_back({Compression::HEIC, BitDepth::UInt16, Components::RGBA});
	cases.push_back({Compression::HEIC, BitDepth::UInt16, Components::Alpha});
	for (const Case& t : cases) {
		const std::shared_ptr<const ImageCodec> codec = ImageCodecs::find(t.compression);
		ASSERT_NE(codec, nullptr) << toString(t.compression);
		const ImageGeometry geometry{32, 16, t.depth, t.components};
		Bytes pixels(geometry.byteCount());
		const std::size_t channels = componentCount(t.components);
		for (int y = 0; y < geometry.height; ++y) {
			for (int x = 0; x < geometry.width; ++x) {
				std::uint8_t* pixel = pixels.data() + (static_cast<std::size_t>(y * geometry.width + x)) * geometry.pixelBytes();
				for (std::size_t k = 0; k < channels; ++k) {
					const float value = channels == 1 || k == 3 ? 0.25f + 0.5f * static_cast<float>(y) / 15.0f : static_cast<float>(x + static_cast<int>(k) * 4) / 44.0f;
					writeComponent(pixel, t.depth, k, value);
				}
			}
		}
		const std::string what = std::string(toString(t.compression)) + " " + std::string(toString(t.depth)) + " " + std::string(toString(t.components));
		const std::optional<Bytes> payload = codec->encode(geometry, pixels, 0.95f);
		if (t.compression == Compression::HEIC && !payload.has_value()) {
			GTEST_SKIP() << "This machine has no HEIF encoder";
		}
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
				const float a = readComponent(pixels.data() + i * geometry.pixelBytes(), t.depth, k);
				const float b = readComponent(decoded->data() + i * geometry.pixelBytes(), t.depth, k);
				worst = std::max(worst, std::abs(a - b));
			}
		}
		EXPECT_LT(worst, 0.06f) << what;
		ImageGeometry other = geometry;
		other.width += 1;
		EXPECT_FALSE(codec->decode(other, *payload).has_value()) << what;
		Bytes truncated(payload->begin(), payload->end() - 1);
		EXPECT_FALSE(codec->decode(geometry, truncated).has_value()) << what;
	}
	const ImageGeometry geometry{4, 4, BitDepth::UInt8, Components::RGBA};
	const Bytes garbage(40, 7);
	EXPECT_FALSE(ImageCodecs::find(Compression::JPEG)->decode(geometry, garbage).has_value());
}

TEST(ImageCompression, WindowsDecodesAJpegPayloadAMacWrote)
{
	// ImageIO's encoding of an 8x4 UInt8 RGBA image at quality 0.95, where pixel (x, y) is
	// R = x * 32, G = y * 64, B = 128, A = 255 - y * 32. The payload itself carries errors of up
	// to 30 levels (0.118) on these steep ramps: GDI+ decodes the identical pixels.
	const char* const text =
	    "YnBsaXN0MDDTAQIDBAUGUWRRY1FhEAhPEQNZ/9j/4AAQSkZJRgABAQAASABIAAD/4QBMRXhpZgAATU0AKgAAAAgAAYdpAAQA"
	    "AAABAAAAGgAAAAAAA6ABAAMAAAABAAEAAKACAAQAAAABAAAACKADAAQAAAABAAAABAAAAAD/7QA4UGhvdG9zaG9wIDMuMAA4"
	    "QklNBAQAAAAAAAA4QklNBCUAAAAAABDUHYzZjwCyBOmACZjs+EJ+/8AAEQgABAAIAwEiAAIRAQMRAf/EAB8AAAEFAQEBAQEB"
	    "AAAAAAAAAAABAgMEBQYHCAkKC//EALUQAAIBAwMCBAMFBQQEAAABfQECAwAEEQUSITFBBhNRYQcicRQygZGhCCNCscEVUtHw"
	    "JDNicoIJChYXGBkaJSYnKCkqNDU2Nzg5OkNERUZHSElKU1RVVldYWVpjZGVmZ2hpanN0dXZ3eHl6g4SFhoeIiYqSk5SVlpeY"
	    "mZqio6Slpqeoqaqys7S1tre4ubrCw8TFxsfIycrS09TV1tfY2drh4uPk5ebn6Onq8fLz9PX29/j5+v/EAB8BAAMBAQEBAQEB"
	    "AQEAAAAAAAABAgMEBQYHCAkKC//EALURAAIBAgQEAwQHBQQEAAECdwABAgMRBAUhMQYSQVEHYXETIjKBCBRCkaGxwQkjM1Lw"
	    "FWJy0QoWJDThJfEXGBkaJicoKSo1Njc4OTpDREVGR0hJSlNUVVZXWFlaY2RlZmdoaWpzdHV2d3h5eoKDhIWGh4iJipKTlJWW"
	    "l5iZmqKjpKWmp6ipqrKztLW2t7i5usLDxMXGx8jJytLT1NXW19jZ2uLj5OXm5+jp6vLz9PX29/j5+v/bAEMAAQEBAQEBAgEB"
	    "AgICAgICAwICAgIDBAMDAwMDBAUEBAQEBAQFBQUFBQUFBQYGBgYGBgcHBwcHCAgICAgICAgICP/bAEMBAQEBAgICAwICAwgF"
	    "BQUICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICP/dAAQAAf/aAAwDAQACEQMRAD8A"
	    "6X9lD/gnb+yx/ox/sH+7/En/AMRX6F/8O7v2WP8AoA/+PJ/8RXK/sodLb/gNfoVX5V4n8d55/bFX/hQq/wDgyfn5n6d9BXxL"
	    "4j/4hxl3/CrX6/8AL2p2j/eP/9lPEROO/9j/4AAQSkZJRgABAQAASABIAAD/4QBARXhpZgAATU0AKgAAAAgAAYdpAAQAAAAB"
	    "AAAAGgAAAAAAAqACAAQAAAABAAAACKADAAQAAAABAAAABAAAAAD/7QA4UGhvdG9zaG9wIDMuMAA4QklNBAQAAAAAAAA4QklN"
	    "BCUAAAAAABDUHYzZjwCyBOmACZjs+EJ+/+IRrElDQ19QUk9GSUxFAAEBAAARnGFwcGwCAAAAbW50ckdSQVlYWVogB9wACAAX"
	    "AA8ALgAPYWNzcEFQUEwAAAAAbm9uZQAAAAAAAAAAAAAAAAAAAAAAAPbWAAEAAAAA0y1hcHBsAAAAAAAAAAAAAAAAAAAAAAAA"
	    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAFZGVzYwAAAMAAAAB5ZHNjbQAAATwAAAgaY3BydAAACVgAAAAjd3RwdAAA"
	    "CXwAAAAUa1RSQwAACZAAAAgMZGVzYwAAAAAAAAAfR2VuZXJpYyBHcmF5IEdhbW1hIDIuMiBQcm9maWxlAAAAAAAAAAAAAAAA"
	    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAG1s"
	    "dWMAAAAAAAAAHwAAAAxza1NLAAAALgAAAYRkYURLAAAAOgAAAbJjYUVTAAAAOAAAAex2aVZOAAAAQAAAAiRwdEJSAAAASgAA"
	    "AmR1a1VBAAAALAAAAq5mckZVAAAAPgAAAtpodUhVAAAANAAAAxh6aFRXAAAAGgAAA0xrb0tSAAAAIgAAA2ZuYk5PAAAAOgAA"
	    "A4hjc0NaAAAAKAAAA8JoZUlMAAAAJAAAA+pyb1JPAAAAKgAABA5kZURFAAAATgAABDhpdElUAAAATgAABIZzdlNFAAAAOAAA"
	    "BNR6aENOAAAAGgAABQxqYUpQAAAAJgAABSZlbEdSAAAAKgAABUxwdFBPAAAAUgAABXZubE5MAAAAQAAABchlc0VTAAAATAAA"
	    "Bgh0aFRIAAAAMgAABlR0clRSAAAAJAAABoZmaUZJAAAARgAABqpockhSAAAAPgAABvBwbFBMAAAASgAABy5hckVHAAAALAAA"
	    "B3hydVJVAAAAOgAAB6RlblVTAAAAPAAAB94AVgFhAGUAbwBiAGUAYwBuAOEAIABzAGkAdgDhACAAZwBhAG0AYQAgADIALAAy"
	    "AEcAZQBuAGUAcgBpAHMAawAgAGcAcgDlACAAMgAsADIAIABnAGEAbQBtAGEALQBwAHIAbwBmAGkAbABHAGEAbQBtAGEAIABk"
	    "AGUAIABnAHIAaQBzAG8AcwAgAGcAZQBuAOgAcgBpAGMAYQAgADIALgAyAEMepQB1ACAAaADsAG4AaAAgAE0A4AB1ACAAeADh"
	    "AG0AIABDAGgAdQBuAGcAIABHAGEAbQBtAGEAIAAyAC4AMgBQAGUAcgBmAGkAbAAgAEcAZQBuAOkAcgBpAGMAbwAgAGQAYQAg"
	    "AEcAYQBtAGEAIABkAGUAIABDAGkAbgB6AGEAcwAgADIALAAyBBcEMAQzBDAEOwRMBD0EMAAgAEcAcgBhAHkALQQzBDAEPAQw"
	    "ACAAMgAuADIAUAByAG8AZgBpAGwAIABnAOkAbgDpAHIAaQBxAHUAZQAgAGcAcgBpAHMAIABnAGEAbQBtAGEAIAAyACwAMgDB"
	    "AGwAdABhAGwA4QBuAG8AcwAgAHMAegD8AHIAawBlACAAZwBhAG0AbQBhACAAMgAuADKQGnUocHCWjlFJXqYAMgAuADKCcl9p"
	    "Y8+P8Md8vBgAINaMwMkAIKwQucgAIAAyAC4AMgAg1QS4XNMMx3wARwBlAG4AZQByAGkAcwBrACAAZwByAOUAIABnAGEAbQBt"
	    "AGEAIAAyACwAMgAtAHAAcgBvAGYAaQBsAE8AYgBlAGMAbgDhACABYQBlAGQA4QAgAGcAYQBtAGEAIAAyAC4AMgXSBdAF3gXU"
	    "ACAF0AXkBdUF6AAgBdsF3AXcBdkAIAAyAC4AMgBHAGEAbQBhACAAZwByAGkAIABnAGUAbgBlAHIAaQBjAQMAIAAyACwAMgBB"
	    "AGwAbABnAGUAbQBlAGkAbgBlAHMAIABHAHIAYQB1AHMAdAB1AGYAZQBuAC0AUAByAG8AZgBpAGwAIABHAGEAbQBtAGEAIAAy"
	    "ACwAMgBQAHIAbwBmAGkAbABvACAAZwByAGkAZwBpAG8AIABnAGUAbgBlAHIAaQBjAG8AIABkAGUAbABsAGEAIABnAGEAbQBt"
	    "AGEAIAAyACwAMgBHAGUAbgBlAHIAaQBzAGsAIABnAHIA5QAgADIALAAyACAAZwBhAG0AbQBhAHAAcgBvAGYAaQBsZm6QGnBw"
	    "XqZ8+2VwADIALgAyY8+P8GWHTvZOAIIsMLAw7DCkMKww8zDeACAAMgAuADIAIDDXMO0w1TChMKQw6wOTA7UDvQO5A7oDzAAg"
	    "A5MDugPBA7kAIAOTA6wDvAO8A7EAIAAyAC4AMgBQAGUAcgBmAGkAbAAgAGcAZQBuAOkAcgBpAGMAbwAgAGQAZQAgAGMAaQBu"
	    "AHoAZQBuAHQAbwBzACAAZABhACAARwBhAG0AbQBhACAAMgAsADIAQQBsAGcAZQBtAGUAZQBuACAAZwByAGkAagBzACAAZwBh"
	    "AG0AbQBhACAAMgAsADIALQBwAHIAbwBmAGkAZQBsAFAAZQByAGYAaQBsACAAZwBlAG4A6QByAGkAYwBvACAAZABlACAAZwBh"
	    "AG0AbQBhACAAZABlACAAZwByAGkAcwBlAHMAIAAyACwAMg4jDjEOBw4qDjUOQQ4BDiEOIQ4yDkAOAQ4jDiIOTA4XDjEOSA4n"
	    "DkQOGwAgADIALgAyAEcAZQBuAGUAbAAgAEcAcgBpACAARwBhAG0AYQAgADIALAAyAFkAbABlAGkAbgBlAG4AIABoAGEAcgBt"
	    "AGEAYQBuACAAZwBhAG0AbQBhACAAMgAsADIAIAAtAHAAcgBvAGYAaQBpAGwAaQBHAGUAbgBlAHIAaQENAGsAaQAgAEcAcgBh"
	    "AHkAIABHAGEAbQBtAGEAIAAyAC4AMgAgAHAAcgBvAGYAaQBsAFUAbgBpAHcAZQByAHMAYQBsAG4AeQAgAHAAcgBvAGYAaQBs"
	    "ACAAcwB6AGEAcgBvAVsAYwBpACAAZwBhAG0AbQBhACAAMgAsADIGOgYnBkUGJwAgADIALgAyACAGRAZIBkYAIAYxBkUGJwYv"
	    "BkoAIAY5BicGRQQeBDEESQQwBE8AIARBBDUEQAQwBE8AIAQzBDAEPAQ8BDAAIAAyACwAMgAtBD8EQAQ+BEQEOAQ7BEwARwBl"
	    "AG4AZQByAGkAYwAgAEcAcgBhAHkAIABHAGEAbQBtAGEAIAAyAC4AMgAgAFAAcgBvAGYAaQBsAGUAAHRleHQAAAAAQ29weXJp"
	    "Z2h0IEFwcGxlIEluYy4sIDIwMTIAAFhZWiAAAAAAAADzUQABAAAAARbMY3VydgAAAAAAAAQAAAAABQAKAA8AFAAZAB4AIwAo"
	    "AC0AMgA3ADsAQABFAEoATwBUAFkAXgBjAGgAbQByAHcAfACBAIYAiwCQAJUAmgCfAKQAqQCuALIAtwC8AMEAxgDLANAA1QDb"
	    "AOAA5QDrAPAA9gD7AQEBBwENARMBGQEfASUBKwEyATgBPgFFAUwBUgFZAWABZwFuAXUBfAGDAYsBkgGaAaEBqQGxAbkBwQHJ"
	    "AdEB2QHhAekB8gH6AgMCDAIUAh0CJgIvAjgCQQJLAlQCXQJnAnECegKEAo4CmAKiAqwCtgLBAssC1QLgAusC9QMAAwsDFgMh"
	    "Ay0DOANDA08DWgNmA3IDfgOKA5YDogOuA7oDxwPTA+AD7AP5BAYEEwQgBC0EOwRIBFUEYwRxBH4EjASaBKgEtgTEBNME4QTw"
	    "BP4FDQUcBSsFOgVJBVgFZwV3BYYFlgWmBbUFxQXVBeUF9gYGBhYGJwY3BkgGWQZqBnsGjAadBq8GwAbRBuMG9QcHBxkHKwc9"
	    "B08HYQd0B4YHmQesB78H0gflB/gICwgfCDIIRghaCG4IggiWCKoIvgjSCOcI+wkQCSUJOglPCWQJeQmPCaQJugnPCeUJ+woR"
	    "CicKPQpUCmoKgQqYCq4KxQrcCvMLCwsiCzkLUQtpC4ALmAuwC8gL4Qv5DBIMKgxDDFwMdQyODKcMwAzZDPMNDQ0mDUANWg10"
	    "DY4NqQ3DDd4N+A4TDi4OSQ5kDn8Omw62DtIO7g8JDyUPQQ9eD3oPlg+zD88P7BAJECYQQxBhEH4QmxC5ENcQ9RETETERTxFt"
	    "EYwRqhHJEegSBxImEkUSZBKEEqMSwxLjEwMTIxNDE2MTgxOkE8UT5RQGFCcUSRRqFIsUrRTOFPAVEhU0FVYVeBWbFb0V4BYD"
	    "FiYWSRZsFo8WshbWFvoXHRdBF2UXiReuF9IX9xgbGEAYZRiKGK8Y1Rj6GSAZRRlrGZEZtxndGgQaKhpRGncanhrFGuwbFBs7"
	    "G2MbihuyG9ocAhwqHFIcexyjHMwc9R0eHUcdcB2ZHcMd7B4WHkAeah6UHr4e6R8THz4faR+UH78f6iAVIEEgbCCYIMQg8CEc"
	    "IUghdSGhIc4h+yInIlUigiKvIt0jCiM4I2YjlCPCI/AkHyRNJHwkqyTaJQklOCVoJZclxyX3JicmVyaHJrcm6CcYJ0kneier"
	    "J9woDSg/KHEooijUKQYpOClrKZ0p0CoCKjUqaCqbKs8rAis2K2krnSvRLAUsOSxuLKIs1y0MLUEtdi2rLeEuFi5MLoIuty7u"
	    "LyQvWi+RL8cv/jA1MGwwpDDbMRIxSjGCMbox8jIqMmMymzLUMw0zRjN/M7gz8TQrNGU0njTYNRM1TTWHNcI1/TY3NnI2rjbp"
	    "NyQ3YDecN9c4FDhQOIw4yDkFOUI5fzm8Ofk6Njp0OrI67zstO2s7qjvoPCc8ZTykPOM9Ij1hPaE94D4gPmA+oD7gPyE/YT+i"
	    "P+JAI0BkQKZA50EpQWpBrEHuQjBCckK1QvdDOkN9Q8BEA0RHRIpEzkUSRVVFmkXeRiJGZ0arRvBHNUd7R8BIBUhLSJFI10kd"
	    "SWNJqUnwSjdKfUrESwxLU0uaS+JMKkxyTLpNAk1KTZNN3E4lTm5Ot08AT0lPk0/dUCdQcVC7UQZRUFGbUeZSMVJ8UsdTE1Nf"
	    "U6pT9lRCVI9U21UoVXVVwlYPVlxWqVb3V0RXklfgWC9YfVjLWRpZaVm4WgdaVlqmWvVbRVuVW+VcNVyGXNZdJ114XcleGl5s"
	    "Xr1fD19hX7NgBWBXYKpg/GFPYaJh9WJJYpxi8GNDY5dj62RAZJRk6WU9ZZJl52Y9ZpJm6Gc9Z5Nn6Wg/aJZo7GlDaZpp8WpI"
	    "ap9q92tPa6dr/2xXbK9tCG1gbbluEm5rbsRvHm94b9FwK3CGcOBxOnGVcfByS3KmcwFzXXO4dBR0cHTMdSh1hXXhdj52m3b4"
	    "d1Z3s3gReG54zHkqeYl553pGeqV7BHtje8J8IXyBfOF9QX2hfgF+Yn7CfyN/hH/lgEeAqIEKgWuBzYIwgpKC9INXg7qEHYSA"
	    "hOOFR4Wrhg6GcobXhzuHn4gEiGmIzokziZmJ/opkisqLMIuWi/yMY4zKjTGNmI3/jmaOzo82j56QBpBukNaRP5GokhGSepLj"
	    "k02TtpQglIqU9JVflcmWNJaflwqXdZfgmEyYuJkkmZCZ/JpomtWbQpuvnByciZz3nWSd0p5Anq6fHZ+Ln/qgaaDYoUehtqIm"
	    "opajBqN2o+akVqTHpTilqaYapoum/adup+CoUqjEqTepqaocqo+rAqt1q+msXKzQrUStuK4trqGvFq+LsACwdbDqsWCx1rJL"
	    "ssKzOLOutCW0nLUTtYq2AbZ5tvC3aLfguFm40blKucK6O7q1uy67p7whvJu9Fb2Pvgq+hL7/v3q/9cBwwOzBZ8Hjwl/C28NY"
	    "w9TEUcTOxUvFyMZGxsPHQce/yD3IvMk6ybnKOMq3yzbLtsw1zLXNNc21zjbOts83z7jQOdC60TzRvtI/0sHTRNPG1EnUy9VO"
	    "1dHWVdbY11zX4Nhk2OjZbNnx2nba+9uA3AXcit0Q3ZbeHN6i3ynfr+A24L3hROHM4lPi2+Nj4+vkc+T85YTmDeaW5x/nqegy"
	    "6LzpRunQ6lvq5etw6/vshu0R7ZzuKO6070DvzPBY8OXxcvH/8ozzGfOn9DT0wvVQ9d72bfb794r4Gfio+Tj5x/pX+uf7d/wH"
	    "/Jj9Kf26/kv+3P9t////wAALCAAEAAgBAREA/8QAHwAAAQUBAQEBAQEAAAAAAAAAAAECAwQFBgcICQoL/8QAtRAAAgEDAwIE"
	    "AwUFBAQAAAF9AQIDAAQRBRIhMUEGE1FhByJxFDKBkaEII0KxwRVS0fAkM2JyggkKFhcYGRolJicoKSo0NTY3ODk6Q0RFRkdI"
	    "SUpTVFVWV1hZWmNkZWZnaGlqc3R1dnd4eXqDhIWGh4iJipKTlJWWl5iZmqKjpKWmp6ipqrKztLW2t7i5usLDxMXGx8jJytLT"
	    "1NXW19jZ2uHi4+Tl5ufo6erx8vP09fb3+Pn6/9sAQwABAQEBAQECAQECAgICAgIDAgICAgMEAwMDAwMEBQQEBAQEBAUFBQUF"
	    "BQUFBgYGBgYGBwcHBwcICAgICAgICAgI/90ABAAB/9oACAEBAAA/AP24/wCG6v2j/wDoNf8Ajrf/ABdf/9kACAAPABEAEwAV"
	    "ABcDdAAAAAAAAAIBAAAAAAAAAAcAAAAAAAAAAAAAAAAAABcG";
	Bytes payload;
	ASSERT_TRUE(base64Decode(text, payload));
	ASSERT_EQ(payload.size(), 5940u);
	const ImageGeometry geometry{8, 4, BitDepth::UInt8, Components::RGBA};
	const std::shared_ptr<const ImageCodec> codec = ImageCodecs::find(Compression::JPEG);
	ASSERT_NE(codec, nullptr);
	std::optional<Bytes> decoded = codec->decode(geometry, payload);
	ASSERT_TRUE(decoded.has_value());
	auto expected = [](int x, int y, std::size_t k) {
		const int values[4] = {x * 32, y * 64, 128, 255 - y * 32};
		return static_cast<float>(values[k]) / 255.0f;
	};
	for (int y = 0; y < geometry.height; ++y) {
		for (int x = 0; x < geometry.width; ++x) {
			const std::uint8_t* pixel = decoded->data() + static_cast<std::size_t>(y * geometry.width + x) * geometry.pixelBytes();
			for (std::size_t k = 0; k < 4; ++k) {
				EXPECT_NEAR(readComponent(pixel, BitDepth::UInt8, k), expected(x, y, k), 0.125f) << "at " << x << "," << y << " channel " << k;
			}
		}
	}
	// A Windows payload of the decoded pixels decodes close to them.
	const std::optional<Bytes> again = codec->encode(geometry, *decoded, 0.95f);
	ASSERT_TRUE(again.has_value());
	const std::optional<Bytes> back = codec->decode(geometry, *again);
	ASSERT_TRUE(back.has_value());
	float worst = 0;
	for (std::size_t i = 0; i < decoded->size(); ++i) {
		worst = std::max(worst, std::abs(static_cast<float>((*decoded)[i]) - static_cast<float>((*back)[i])) / 255.0f);
	}
	EXPECT_LT(worst, 0.1f);
}

TEST(ImageCompression, WindowsCodecsRunOnAThreadThatChoseASingleThreadedApartment)
{
	const ImageGeometry geometry{16, 8, BitDepth::UInt8, Components::RGBA};
	const Bytes pixels(geometry.byteCount(), 128);
	std::optional<Bytes> decoded;
	std::thread worker([&]() {
		ASSERT_TRUE(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
		const std::shared_ptr<const ImageCodec> codec = ImageCodecs::find(Compression::JPEG);
		const std::optional<Bytes> payload = codec->encode(geometry, pixels, 0.9f);
		if (payload) {
			decoded = codec->decode(geometry, *payload);
		}
		CoUninitialize();
	});
	worker.join();
	ASSERT_TRUE(decoded.has_value());
	EXPECT_NEAR(static_cast<int>((*decoded)[0]), 128, 2);
}
#endif

TEST(ImageCompression, AnEnvelopeLengthTheBlockCannotHoldIsAnError)
{
	for (const Compression compression : {Compression::LZ4, Compression::Zlib}) {
		const Bytes good = envelopeCompress(Bytes(8192, 7), compression);
		Bytes out;
		ASSERT_TRUE(envelopeDecompress(good, out).ok());
		if (good.size() == out.size()) {
			continue;  // no such codec here
		}
		// The length is the eight bytes after the signature, the version, and the codec.
		for (const std::size_t place : {std::size_t{9}, std::size_t{10}, std::size_t{13}}) {
			Bytes bad = good;
			bad[place] = 0x40;
			Error error;
			EXPECT_NO_THROW(error = envelopeDecompress(bad, out));
			EXPECT_EQ(error.code(), ErrorCode::Codec) << place;
		}
	}
	EXPECT_FALSE(lz4Decompress(Bytes{0x10, 7}, std::size_t{1} << 40).has_value());
}

TEST(ImageCompression, ABlockThatExpandsFarDecodesWhole)
{
	const Bytes zeros((std::size_t{5} << 20) + 3, 0);
	for (const Compression compression : {Compression::LZ4, Compression::LZFSE, Compression::Zlib, Compression::LZMA}) {
		Bytes out;
		ASSERT_TRUE(envelopeDecompress(envelopeCompress(zeros, compression), out).ok()) << toString(compression);
		EXPECT_EQ(out, zeros) << toString(compression);
	}
}

TEST(ImageGeometry, AByteCountPastTheAddressSpaceIsInvalid)
{
	ImageGeometry geometry;
	geometry.width = geometry.height = 1 << 30;
	geometry.depth = BitDepth::Float;
	geometry.components = Components::RGBA;
	EXPECT_FALSE(geometry.valid());
	geometry.width = (1 << 30) + (1 << 15);
	geometry.height = (1 << 30) - (1 << 15) + 1;
	EXPECT_FALSE(geometry.valid());
	geometry.height = 1;
	EXPECT_TRUE(geometry.valid());
}
