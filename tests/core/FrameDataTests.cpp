// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/FrameData.hpp>

#include "FakeServices.hpp"

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

std::filesystem::path freshDirectory(const char* name)
{
	static int counter = 0;
	const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("ofxgrip-framedata-" + ofxgrip::testing::currentTestTag() + "-" + std::to_string(++counter)) / name;
	std::error_code ec;
	std::filesystem::remove_all(dir.parent_path(), ec);
	std::filesystem::create_directories(dir, ec);
	return dir;
}

Bytes bytesOf(std::size_t n, std::uint8_t fill)
{
	return Bytes(n, fill);
}

}  // namespace

TEST(FrameData, StoresSparseRecordsAndSeeksBackward)
{
	FrameData data;
	EXPECT_FALSE(data.dirty());
	EXPECT_EQ(data.size(), 0u);
	EXPECT_FALSE(data.at(0).has_value());
	EXPECT_FALSE(data.latestAtOrBefore(10).has_value());
	data.set(10, Bytes{1});
	data.set(20, Bytes{2});
	data.set(5, Bytes{3});
	EXPECT_TRUE(data.dirty());
	EXPECT_EQ(data.size(), 3u);
	EXPECT_EQ(data.frames(), (std::vector<long>{5, 10, 20}));
	EXPECT_TRUE(data.has(10));
	EXPECT_FALSE(data.has(11));
	EXPECT_EQ(*data.at(10), Bytes{1});
	long found = -1;
	EXPECT_EQ(*data.latestAtOrBefore(15, &found), Bytes{1});
	EXPECT_EQ(found, 10);
	EXPECT_EQ(*data.latestAtOrBefore(20, &found), Bytes{2});
	EXPECT_EQ(found, 20);
	EXPECT_EQ(*data.latestAtOrBefore(100), Bytes{2});
	EXPECT_FALSE(data.latestAtOrBefore(4).has_value());
	EXPECT_EQ(*data.latestAtOrBefore(5), Bytes{3});
	data.remove(10);
	data.remove(999);
	EXPECT_EQ(data.size(), 2u);
	data.clearDirty();
	data.clear();
	EXPECT_TRUE(data.dirty());
	data.clearDirty();
	data.clear();
	EXPECT_FALSE(data.dirty());
	data.frameDuration = 1.0 / 25.0;
	EXPECT_EQ(data.frameIndexFor(1.0), 25);
	EXPECT_EQ(data.frameIndexFor(0.039), 0);
	data.frameDuration = 0.0;
	EXPECT_EQ(data.frameIndexFor(3.7), 3);
}

TEST(FrameData, CodecRoundTripsInlineRecords)
{
	FrameData data;
	data.frameDuration = 1.0 / 30.0;
	data.instanceUuid = "ABC";
	data.header["note"] = Value("hi");
	data.header["scale"] = Value(2.5);
	data.set(1, Bytes{1, 2, 3});
	data.set(-4, Bytes{});
	data.setSpillThreshold(FrameData::kNeverSpill);
	const Bytes encoded = data.encode();
	FrameData back;
	ASSERT_TRUE(FrameData::decode(encoded, {}, back).ok());
	EXPECT_DOUBLE_EQ(back.frameDuration, 1.0 / 30.0);
	EXPECT_EQ(back.instanceUuid, "ABC");
	EXPECT_EQ(back.header.at("note"), Value("hi"));
	EXPECT_EQ(back.header.at("scale"), Value(2.5));
	EXPECT_EQ(back.spillThreshold(), FrameData::kNeverSpill);
	EXPECT_EQ(*back.at(1), (Bytes{1, 2, 3}));
	EXPECT_EQ(*back.at(-4), Bytes{});
	EXPECT_FALSE(back.dirty());
	EXPECT_FALSE(back.isSpilled(1));
	for (std::size_t cut = 0; cut < encoded.size(); ++cut) {
		FrameData partial;
		EXPECT_FALSE(FrameData::decode(std::span<const std::uint8_t>(encoded.data(), cut), {}, partial).ok()) << cut;
	}
	Bytes newer = encoded;
	newer[4] = 9;
	FrameData out;
	EXPECT_EQ(FrameData::decode(newer, {}, out).code(), ErrorCode::Codec);
}

TEST(FrameData, SpillsLargeRecordsToTheCacheFolder)
{
	const std::filesystem::path dir = freshDirectory("spill");
	FrameData data;
	data.instanceUuid = "INST";
	data.setSpillDirectory(dir / "sub");
	data.setSpillThreshold(16);
	EXPECT_EQ(data.spillThreshold(), 16u);
	EXPECT_EQ(data.spillDirectory(), dir / "sub");
	data.set(3, bytesOf(100, 7));
	data.set(4, bytesOf(8, 1));
	EXPECT_EQ(data.spillFileFor(3), dir / "sub" / "INST-3.ogfd");
	const Bytes encoded = data.encode();
	EXPECT_TRUE(data.isSpilled(3));
	EXPECT_FALSE(data.isSpilled(4));
	EXPECT_TRUE(std::filesystem::exists(data.spillFileFor(3)));
	EXPECT_LT(encoded.size(), 100u);
	// The record stays readable from the writer and from a decoded copy.
	EXPECT_EQ(data.at(3)->size(), 100u);
	FrameData back;
	ASSERT_TRUE(FrameData::decode(encoded, dir / "sub", back).ok());
	EXPECT_TRUE(back.isSpilled(3));
	ASSERT_TRUE(back.at(3).has_value());
	EXPECT_EQ(back.at(3)->size(), 100u);
	EXPECT_EQ((*back.at(3))[99], 7);
	EXPECT_EQ(*back.at(4), bytesOf(8, 1));
	long found = 0;
	EXPECT_EQ(back.latestAtOrBefore(3, &found)->size(), 100u);
	// Re-encoding a decoded store keeps the marker without re-reading the file.
	const Bytes again = back.encode();
	EXPECT_EQ(again.size(), encoded.size());
	// Without the spill files, the record reads as missing and the seek skips it.
	FrameData elsewhere;
	ASSERT_TRUE(FrameData::decode(encoded, dir / "nowhere", elsewhere).ok());
	EXPECT_FALSE(elsewhere.at(3).has_value());
	EXPECT_EQ(*elsewhere.latestAtOrBefore(5, &found), bytesOf(8, 1));
	EXPECT_EQ(found, 4);
	EXPECT_FALSE(elsewhere.latestAtOrBefore(3).has_value());
	// Removing a spilled record deletes its file; clearing deletes the rest.
	data.set(5, bytesOf(50, 2));
	data.encode();
	EXPECT_TRUE(std::filesystem::exists(data.spillFileFor(5)));
	data.remove(5);
	EXPECT_FALSE(std::filesystem::exists(data.spillFileFor(5)));
	data.clear();
	EXPECT_FALSE(std::filesystem::exists(data.spillFileFor(3)));
	// No spill directory, no spill, however large the record.
	FrameData inline_;
	inline_.setSpillThreshold(1);
	inline_.set(1, bytesOf(100, 3));
	const Bytes whole = inline_.encode();
	EXPECT_GT(whole.size(), 100u);
	EXPECT_FALSE(inline_.isSpilled(1));
	// An unwritable spill directory (under a regular file) keeps the record inline.
	const std::filesystem::path blocker = freshDirectory("blocker") / "file";
	{
		std::ofstream out(blocker);
		out << "not a directory";
	}
	FrameData blocked;
	blocked.setSpillDirectory(blocker / "nowhere");
	blocked.setSpillThreshold(1);
	blocked.set(1, bytesOf(100, 3));
	EXPECT_GT(blocked.encode().size(), 100u);
	EXPECT_FALSE(blocked.isSpilled(1));
	EXPECT_EQ(FrameData().spillFileFor(2).filename(), "frame-2.ogfd");
}

namespace {

/*! Stored bytes whose one record lies in the spill file of an instance. */
Bytes spilledDocument(const std::string& instance, std::uint32_t length)
{
	FrameData data;
	data.instanceUuid = "NAME";
	data.setSpillDirectory(freshDirectory("document"));
	data.setSpillThreshold(4);
	data.set(0, bytesOf(length, 7));
	const Bytes stored = data.encode();
	Bytes name;
	ByteWriter(name).str("NAME");
	Bytes other;
	ByteWriter(other).str(instance);
	const auto at = std::search(stored.begin(), stored.end(), name.begin(), name.end());
	Bytes out(stored.begin(), at);
	out.insert(out.end(), other.begin(), other.end());
	out.insert(out.end(), at + static_cast<std::ptrdiff_t>(name.size()), stored.end());
	return out;
}

}  // namespace

TEST(FrameData, AStoredIdentifierNamesNoFileOutsideTheFolder)
{
	const std::filesystem::path spill = freshDirectory("spill");
	std::ofstream(spill.parent_path() / "text.txt") << "the user's text";
	for (const std::string& instance : {std::string("../text.txt") + '\0', std::string("../text"), std::string("/text"), std::string("a/b"), std::string("a\\b"), std::string(65, 'a')}) {
		FrameData data;
		// The document opens without the record.
		ASSERT_TRUE(FrameData::decode(spilledDocument(instance, 15), spill, data).ok()) << instance;
		EXPECT_TRUE(data.instanceUuid.empty()) << instance;
		EXPECT_EQ(data.size(), 0u) << instance;
		data.clear();
	}
	// An identifier set in code is held to the same names.
	FrameData data;
	data.instanceUuid = std::string("../text.txt") + '\0';
	data.setSpillDirectory(spill);
	data.setSpillThreshold(4);
	data.set(0, bytesOf(15, 7));
	EXPECT_TRUE(data.spillFileFor(0).empty());
	FrameData back;
	ASSERT_TRUE(FrameData::decode(data.encode(), spill, back).ok());
	EXPECT_EQ(back.at(0), bytesOf(15, 7));
	data.clear();
	std::ifstream in(spill.parent_path() / "text.txt");
	EXPECT_EQ(std::string(std::istreambuf_iterator<char>(in), {}), "the user's text");
}

TEST(FrameData, ACutSpillFileIsNoRecord)
{
	const std::filesystem::path spill = freshDirectory("spill");
	FrameData data;
	data.instanceUuid = "INST";
	data.setSpillDirectory(spill);
	data.setSpillThreshold(1000);
	data.set(0, bytesOf(2000, 7));
	const Bytes stored = data.encode();
	std::filesystem::resize_file(data.spillFileFor(0), 100);
	FrameData back;
	ASSERT_TRUE(FrameData::decode(stored, spill, back).ok());
	EXPECT_FALSE(back.at(0).has_value());
}

#if !defined(_WIN32)
TEST(FrameData, ARecordThatDoesNotFitTheDiskStaysInTheBytes)
{
	const std::filesystem::path spill = freshDirectory("spill");
	FrameData data;
	data.instanceUuid = "INST";
	data.setSpillDirectory(spill);
	data.setSpillThreshold(1000);
	data.set(0, bytesOf(2000, 7));
	Bytes stored;
	{
		const FullDisk full;
		stored = data.encode();
	}
	FrameData back;
	ASSERT_TRUE(FrameData::decode(stored, spill, back).ok());
	EXPECT_EQ(back.at(0), bytesOf(2000, 7));
}
#endif

TEST(FrameData, EveryHeaderAndFrameNumberItTakesComesBack)
{
	FrameData data;
	for (int i = 0; i < 65'537; ++i) {
		data.header["h" + std::to_string(i)] = Value(i);
	}
	const long far = std::numeric_limits<long>::max() - 1;
	data.set(1, Bytes{1});
	data.set(far, Bytes{2});
	data.set(-far, Bytes{3});
	FrameData back;
	ASSERT_TRUE(FrameData::decode(data.encode(), {}, back).ok());
	EXPECT_EQ(back.header.size(), 65'537u);
	EXPECT_EQ(back.at(1), Bytes{1});
	EXPECT_EQ(back.at(far), Bytes{2});
	EXPECT_EQ(back.at(-far), Bytes{3});
}

TEST(FrameData, ADurationThatIsNoneCountsSecondsAndATinyOneStaysInRange)
{
	FrameData data;
	for (const double duration : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN()}) {
		data.frameDuration = duration;
		EXPECT_EQ(data.frameIndexFor(12.5), 12);
	}
	EXPECT_EQ(data.frameIndexFor(std::numeric_limits<double>::quiet_NaN()), 0);
	data.frameDuration = std::numeric_limits<double>::denorm_min();
	EXPECT_EQ(data.frameIndexFor(12.0), std::numeric_limits<long>::max());
}

TEST(FrameData, OnlyAWideRangeNeedsTheSecondVersion)
{
	const auto versionOf = [](FrameData& data) {
		const Bytes stored = data.encode();
		return static_cast<int>(stored.at(4));
	};
	FrameData data;
	data.header["Points"] = Value(3);
	data.set(std::numeric_limits<std::int32_t>::min(), Bytes{1});
	data.set(std::numeric_limits<std::int32_t>::max(), Bytes{2});
	// An earlier OfxGrip reads version 1.
	EXPECT_EQ(versionOf(data), 1);
	FrameData back;
	ASSERT_TRUE(FrameData::decode(data.encode(), {}, back).ok());
	EXPECT_EQ(back.frames(), data.frames());
	if constexpr (sizeof(long) > sizeof(std::int32_t)) {
		data.set(static_cast<long>(std::int64_t{1} << 40), Bytes{3});
		EXPECT_EQ(versionOf(data), 2);
	}
}
