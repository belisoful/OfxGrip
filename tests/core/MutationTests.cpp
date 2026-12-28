// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Every decoder of the tools over changed forms of a valid input. The seeds are fixed, so a failure
// repeats. A sanitizer build finds what no expectation here sees.
#include <ofxgrip/core/CompressedImage.hpp>
#include <ofxgrip/core/Curve.hpp>
#include <ofxgrip/core/Digest.hpp>
#include <ofxgrip/core/FlatType.hpp>
#include <ofxgrip/core/FrameData.hpp>
#include <ofxgrip/core/Gradient.hpp>
#include <ofxgrip/core/Histogram.hpp>
#include <ofxgrip/core/ImageCompression.hpp>
#include <ofxgrip/core/InferenceDiskCache.hpp>
#include <ofxgrip/core/InstanceChannel.hpp>
#include <ofxgrip/core/KernelLayout.hpp>
#include <ofxgrip/core/KernelMetadata.hpp>
#include <ofxgrip/core/KernelValues.hpp>
#include <ofxgrip/core/LicensingSeam.hpp>
#include <ofxgrip/core/ObjectTrackerData.hpp>
#include <ofxgrip/core/Path.hpp>
#include <ofxgrip/core/Rules.hpp>
#include <ofxgrip/core/SimulationStore.hpp>
#include <ofxgrip/core/StoreKitLicensing.hpp>
#include <ofxgrip/core/StoreKitTransaction.hpp>
#include <ofxgrip/core/StringTable.hpp>
#include <ofxgrip/core/UrlWhitelist.hpp>
#include <ofxgrip/core/ValueDictionary.hpp>

#include "StoreKitFixtures.hpp"

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>

using namespace ofxgrip;
namespace fs = std::filesystem;

namespace {

constexpr int kRounds = 1000;
constexpr int kSlowRounds = 50;

/*! Changes, cuts, and repeats bytes at random places. */
class Mutator {
public:
	explicit Mutator(std::uint64_t seed) : random_(seed) {}

	Bytes operator()(Bytes in)
	{
		static constexpr std::array<std::uint8_t, 8> kSpecial{0, 1, 0x7F, 0x80, 0xFF, 0xFE, 0x10, 0x40};
		for (std::size_t edits = 1 + below(4); edits > 0 && !in.empty(); --edits) {
			const std::size_t at = below(in.size());
			const auto from = in.begin() + static_cast<std::ptrdiff_t>(at);
			const auto past = [&](std::size_t most) { return in.begin() + static_cast<std::ptrdiff_t>(std::min(in.size(), at + 1 + below(most))); };
			switch (below(7)) {
			case 0: in[at] = static_cast<std::uint8_t>(random_()); break;
			case 1: in[at] ^= static_cast<std::uint8_t>(1u << below(8)); break;
			case 2: in[at] = kSpecial[below(kSpecial.size())]; break;
			case 3: in.resize(at); break;
			case 4: in.erase(from, past(16)); break;
			case 5: {
				const Bytes piece(from, past(24));
				in.insert(in.begin() + static_cast<std::ptrdiff_t>(below(in.size())), piece.begin(), piece.end());
				break;
			}
			default:
				for (std::size_t i = at; i < std::min(in.size(), at + 4); ++i) {
					in[i] = below(2) == 0 ? 0xFF : 0;
				}
				break;
			}
		}
		return in;
	}

private:
	std::size_t below(std::size_t n) { return n == 0 ? 0 : static_cast<std::size_t>(random_() % n); }
	std::mt19937_64 random_;
};

std::string textOf(const Bytes& bytes)
{
	return {bytes.begin(), bytes.end()};
}

Bytes bytesOf(std::string_view text)
{
	return {text.begin(), text.end()};
}

/*! Reads the valid input and its changed forms. `read` returns whether it took the input. */
template <class Read>
void attack(const std::string& name, const Bytes& valid, Read read, int rounds = kRounds)
{
	ASSERT_TRUE(read(valid)) << name << " refuses the valid input";
	std::uint64_t seed = 1469598103934665603u;
	for (const char c : name) {
		seed = (seed ^ static_cast<unsigned char>(c)) * 1099511628211u;
	}
	Mutator mutate(seed);
	for (int round = 0; round < rounds; ++round) {
		EXPECT_NO_THROW(static_cast<void>(read(mutate(valid)))) << name << " " << round;
	}
}

/*! A decoder with an encoder: what it takes encodes, and decodes to the same bytes again. */
template <class T>
void attackCoded(const std::string& name, const T& value)
{
	attack(name, value.encode(), [&](const Bytes& in) {
		T out;
		if (!T::decode(in, out).ok()) {
			return false;
		}
		const Bytes again = out.encode();
		T back;
		EXPECT_TRUE(T::decode(again, back).ok()) << name;
		EXPECT_EQ(back.encode(), again) << name;
		return true;
	});
}

std::string contentOf(const fs::path& file)
{
	std::ifstream in(file, std::ios::binary);
	return {std::istreambuf_iterator<char>(in), {}};
}

struct Note {
	static constexpr std::uint16_t kVersion = 2;
	std::string text{"note"};
	double number{1.5};
	bool operator==(const Note&) const = default;
	void encode(ByteWriter& w) const
	{
		w.str(text);
		w.f64(number);
	}
	static bool decode(ByteReader& r, std::uint16_t, Note& out) { return r.str(out.text) && r.f64(out.number); }
};

ImageBuffer picture()
{
	ImageDesc desc;
	desc.bounds = desc.regionOfDefinition = {0, 0, 16, 8};
	ImageBuffer image(desc);
	for (int y = 0; y < 8; ++y) {
		for (int x = 0; x < 16; ++x) {
			for (std::size_t c = 0; c < 4; ++c) {
				writeComponent(image.view().pixel(x, y), desc.depth, c, static_cast<float>(x + y) / 32.0f);
			}
		}
	}
	return image;
}

class Mutations : public ::testing::Test {
protected:
	void SetUp() override
	{
		folder = fs::temp_directory_path() / ("ofxgrip-mutations-" + ofxgrip::testing::currentTestTag());
		fs::remove_all(folder);
		fs::create_directories(folder);
	}
	void TearDown() override { fs::remove_all(folder); }
	fs::path folder;
};

}  // namespace

TEST_F(Mutations, OfAValueReadSafely)
{
	ValueDictionary dictionary;
	dictionary.setBool(true);
	dictionary.setNumber(2.5);
	dictionary.setString("text");
	dictionary.setRgba({1, 0.5, 0, 1});
	dictionary.set("list", ValueNode::Array{Value(1), Value(std::string("b")), ValueNode(ValueNode::Map{{"k", Value(Bytes{1, 2})}})});
	dictionary.setExemptPaths({"list/0"});
	attackCoded("ValueDictionary", dictionary);
	attackCoded("GradientData", GradientData({{0, {1, 0, 0, 1}, 0.5}, {0.4, {0, 1, 0, 1}, 0.2}, {1, {0, 0, 1, 0}, 0.5}}));
	CurveSet curves;
	curves.setCurve("luma", CurveData(std::vector<Point2D>{{0, 0.1}, {0.4, 0.8}, {1, 1}}, CurveRole::Remap, CurveDomain::Linear));
	curves.setCurve("hue", CurveData(std::vector<Point2D>{{0.1, 0.1}, {0.6, 0.8}}, CurveRole::Shift, CurveDomain::Circular));
	attackCoded("CurveSet", curves);
	attackCoded("HistogramLevels", HistogramLevels{});
	attackCoded("PathData", PathData::fromLocations(std::vector<Point2D>{{0, 0}, {1, 0}, {1, 1}}, true));
	attackCoded("UrlWhitelist", UrlWhitelist::defaultVideo());
	attack("BodyTransforms", encodeBodyTransforms({{"a", Float4x4{}}, {"b", Float4x4{}}}), [](const Bytes& in) {
		BodyTransforms out;
		return decodeBodyTransforms(in, out).ok();
	});
	ObjectTrackerData tracker;
	tracker.label = "face";
	tracker.smoothing = 2;
	tracker.anchorParameters = {4, 5};
	for (int i = 0; i < 12; ++i) {
		tracker.setSample(i * 2, TrackerSample{});
	}
	attackCoded("ObjectTrackerData", tracker);
	attack("ObjectTrackerData use", tracker.encode(), [](const Bytes& in) {
		ObjectTrackerData out;
		if (!ObjectTrackerData::decode(in, out).ok()) {
			return false;
		}
		static_cast<void>(out.transformAt(12));
		return true;
	});
	LicenseEntitlement entitlement;
	entitlement.productId = "product";
	entitlement.providerName = "file";
	entitlement.issuedAt = 1'800'000'000;
	attackCoded("LicenseEntitlement", entitlement);
}

TEST_F(Mutations, OfAStoreReadSafely)
{
	FrameData data;
	data.instanceUuid = "0f8fad5b-d9cb-469f-a165-70867728950e";
	data.setSpillDirectory(folder);
	data.setSpillThreshold(64);
	data.header["model"] = Value(std::string("m"));
	for (long i = 0; i < 6; ++i) {
		data.set(i, Bytes(i == 3 ? 100 : 10, static_cast<std::uint8_t>(i)));
	}
	attack("FrameData", data.encode(), [&](const Bytes& in) {
		FrameData out;
		if (!FrameData::decode(in, folder, out).ok()) {
			return false;
		}
		for (const long frame : out.frames()) {
			static_cast<void>(out.at(frame));
		}
		static_cast<void>(out.latestAtOrBefore(4));
		return true;
	});

	const FlatTypeOf<Note> type;
	Note note;
	attack("FlatType", type.flatten(&note), [&](const Bytes& in) { return type.unflatten(in).ok(); });

	const ImageBuffer image = picture();
	InferenceDiskCache cache(folder / "disk");
	const std::string key = InferenceDiskCache::key("signature", image.view());
	ASSERT_TRUE(cache.store(key, image.view()).ok());
	const fs::path file = fs::directory_iterator(folder / "disk")->path();
	attack("InferenceDiskCache", bytesOf(contentOf(file)), [&](const Bytes& changed) {
		std::ofstream(file, std::ios::binary | std::ios::trunc) << textOf(changed);
		return cache.find(key) != nullptr;
	}, kSlowRounds);
}

TEST_F(Mutations, OfAnImageReadSafely)
{
	const ImageBuffer image = picture();
	for (const Compression codec : {Compression::None, Compression::LZ4, Compression::LZFSE, Compression::JPEG, Compression::HEIC}) {
		const std::optional<CompressedImage> stored = CompressedImage::make(image.view(), codec);
		ASSERT_TRUE(stored.has_value());
		const bool slow = codec == Compression::JPEG || codec == Compression::HEIC;
		attack("CompressedImage " + std::string(toString(codec)), stored->encode(), [](const Bytes& in) {
			const std::optional<CompressedImage> out = CompressedImage::decode(in);
			if (!out) {
				return false;
			}
			const std::optional<Bytes> pixels = out->pixels();
			EXPECT_TRUE(!pixels || pixels->size() == out->uncompressedLength());
			return true;
		}, slow ? kSlowRounds : kRounds);
	}
	Bytes plain(3000);
	for (std::size_t i = 0; i < plain.size(); ++i) {
		plain[i] = static_cast<std::uint8_t>(i * i / 7);
	}
	const std::optional<Bytes> block = lz4Compress(plain);
	ASSERT_TRUE(block.has_value());
	attack("lz4Decompress", *block, [&](const Bytes& in) {
		const std::optional<Bytes> out = lz4Decompress(in, plain.size());
		return out && out->size() == plain.size();
	});
	for (const Compression codec : {Compression::LZ4, Compression::Zlib}) {
		attack("envelope " + std::string(toString(codec)), envelopeCompress(plain, codec), [](const Bytes& in) {
			Bytes out;
			return envelopeDecompress(in, out).ok();
		});
	}
}

TEST_F(Mutations, OfATextReadSafely)
{
	ChannelMessage message;
	message.id = "id";
	message.kind = "apply";
	message.pluginUuid = "plugin";
	message.payload = PlistValue(PlistDict{{"n", PlistValue(1.5)}, {"b", PlistValue(true)}, {"s", PlistValue("a & b < c")}, {"d", PlistValue(PlistArray{PlistValue(std::int64_t{4})})}});
	attack("ChannelMessage", bytesOf(writePlist(message.toPlist())), [](const Bytes& in) {
		PlistValue plist;
		if (!parsePlist(textOf(in), plist).ok()) {
			return false;
		}
		PlistValue again;
		EXPECT_TRUE(parsePlist(writePlist(plist), again).ok());
		ChannelInstanceRecord record;
		StoreKitEntitlementRecord entitlement;
		static_cast<void>(ChannelInstanceRecord::fromPlist(plist, record));
		static_cast<void>(StoreKitEntitlementRecord::fromPlist(plist, entitlement));
		ChannelMessage out;
		return ChannelMessage::fromPlist(plist, out).ok();
	});
	attack("Rule", bytesOf("(amount > 0.5 && !(mode == \"fast\")) || count != 3 || on"), [](const Bytes& in) {
		Rule rule;
		if (!Rule::parse(textOf(in), rule).ok()) {
			return false;
		}
		MapRuleContext context;
		context.values["amount"] = Value(0.7);
		context.values["mode"] = Value(std::string("fast"));
		bool out = false;
		static_cast<void>(rule.evaluate(context, out));
		return true;
	});
	attack("StringTable", bytesOf("/* c */ \"key\" = \"va\\nlue\"; // d\n bare.key = \"x\";"), [](const Bytes& in) {
		StringTable out;
		return StringTable::parseStrings(textOf(in), out).ok();
	});
	attack("hex digest", bytesOf(hexDigest(sha256("a"))), [](const Bytes& in) {
		Sha256Digest out{};
		return parseHexDigest(textOf(in), out);
	});
	attack("urlHost", bytesOf("https://user@www.youtube.com:80/watch?v=1#a"), [](const Bytes& in) {
		static_cast<void>(urlHost(textOf(in)));
		return UrlWhitelist::defaultVideo().matches(textOf(in));
	});
	attack("date", bytesOf("2026-10-11T12:00:00.5+02:00"), [](const Bytes& in) {
		std::int64_t seconds = 0;
		return parseIso8601(textOf(in), seconds);
	});
}

TEST_F(Mutations, OfAStoreKitTransactionDoNotVerify)
{
#if !defined(__APPLE__)
	GTEST_SKIP() << "App Store signatures are checked only on the Mac";
#else
	Bytes root;
	ASSERT_TRUE(base64Decode(ofxgrip::testing::storekit::kTestRoot, root));
	const std::string jws = ofxgrip::testing::storekit::kPerpetual;
	attack("StoreKit transaction", bytesOf(jws), [&](const Bytes& in) {
		StoreKitTransaction out;
		const bool verified = verifyStoreKitTransaction(textOf(in), out, {root}).ok();
		EXPECT_TRUE(!verified || out.productId == "com.example.forge.pro") << out.productId;
		return verified;
	}, kRounds / 4);
#endif
}

TEST_F(Mutations, OfAKernelsTextsReadSafely)
{
	const std::string layoutText = contentOf(fs::path(OFXGRIP_KERNEL_FIXTURES) / "GripBlur.metal.json");
	const std::string source = contentOf(fs::path(OFXGRIP_KERNEL_FIXTURES) / "GripBlur.slang");
	KernelMetadata metadata;
	ASSERT_TRUE(KernelMetadata::scan(source, metadata).ok());
	attack("KernelLayout", bytesOf(layoutText), [&](const Bytes& in) {
		KernelLayout out;
		if (!KernelLayout::parse(textOf(in), out).ok()) {
			return false;
		}
		KernelBindingPlan plan;
		if (out.uniformsLength() <= 1u << 20 && KernelBindingPlan::resolve(out, metadata, plan).ok()) {
			static_cast<void>(packKernelUniforms(out, plan, {}, 1.0));
		}
		return true;
	}, kRounds / 4);
	KernelLayout layout;
	ASSERT_TRUE(KernelLayout::parse(layoutText, layout).ok());
	attack("KernelMetadata", bytesOf(source), [&](const Bytes& in) {
		KernelMetadata out;
		if (!KernelMetadata::scan(textOf(in), out).ok()) {
			return false;
		}
		KernelBindingPlan plan;
		static_cast<void>(KernelBindingPlan::resolve(layout, out, plan));
		return true;
	}, kRounds / 4);
}
