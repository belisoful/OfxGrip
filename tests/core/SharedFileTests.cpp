// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/PathText.hpp>
#include <ofxgrip/core/SharedFile.hpp>

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>

using namespace ofxgrip;

namespace {

std::filesystem::path freshFolder()
{
	const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("ofxgrip-shared-" + ofxgrip::testing::currentTestTag());
	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
	std::filesystem::create_directories(dir, ec);
	return dir;
}

void writeText(const std::filesystem::path& file, const std::string& text)
{
	std::ofstream out(file, std::ios::binary | std::ios::trunc);
	out << text;
}

}  // namespace

TEST(SharedFile, ReplacesAFileAndReadsItBack)
{
	const std::filesystem::path dir = freshFolder();
	const std::filesystem::path target = dir / "record.plist";
	writeText(target, "old");
	writeText(dir / "record.tmp", "new");
	ASSERT_TRUE(replaceFile(dir / "record.tmp", target).ok());
	EXPECT_FALSE(std::filesystem::exists(dir / "record.tmp"));
	std::string text;
	ASSERT_TRUE(readSharedFile(target, text));
	EXPECT_EQ(text, "new");
}

TEST(SharedFile, AMissingFileReadsAsFalseAndAMissingSourceFailsTheReplace)
{
	const std::filesystem::path dir = freshFolder();
	std::string text;
	EXPECT_FALSE(readSharedFile(dir / "absent", text));
	const Error e = replaceFile(dir / "absent", dir / "target");
	EXPECT_FALSE(e.ok());
}

TEST(SharedFile, AReaderNeverBlocksAReplaceOrSeesAPartialFile)
{
	const std::filesystem::path dir = freshFolder();
	const std::filesystem::path target = dir / "record.plist";
	const std::string first(4096, 'a');
	const std::string second(4096, 'b');
	writeText(target, first);
	std::atomic<bool> done{false};
	std::atomic<int> badReads{0};
	std::thread reader([&] {
		while (!done.load()) {
			std::string text;
			if (!readSharedFile(target, text) || (text != first && text != second)) {
				badReads.fetch_add(1);
			}
		}
	});
	int failedWrites = 0;
	for (int i = 0; i < 200; ++i) {
		const std::filesystem::path temporary = dir / ("record." + std::to_string(i) + ".tmp");
		writeText(temporary, i % 2 == 0 ? second : first);
		if (!replaceFile(temporary, target).ok()) {
			++failedWrites;
		}
	}
	done.store(true);
	reader.join();
	EXPECT_EQ(failedWrites, 0);
	EXPECT_EQ(badReads.load(), 0);
}

TEST(SharedFile, AFailedWriteNamesAPathOutsideTheCodePage)
{
	const std::string name = "\xD0\x96\xE6\x97\xA5";
	const std::filesystem::path folder = freshFolder() / pathFromText(name);
	const Error e = writeSharedFile(folder / "text", "one");
	ASSERT_FALSE(e.ok());
	EXPECT_NE(e.describe().find(name), std::string::npos) << e.describe();
	ASSERT_FALSE(replaceFile(folder / "absent", folder / "text").ok());
	std::filesystem::create_directories(folder);
	EXPECT_TRUE(writeSharedFile(folder / "text", "one").ok());
	std::filesystem::remove_all(folder.parent_path());
}

TEST(SharedFile, WritesAFileWithALongName)
{
	const std::filesystem::path folder = freshFolder();
#if defined(_WIN32)
	// The whole path has room for 259 characters.
	const std::size_t length = 245 - folder.native().size() - 1;
#else
	const std::size_t length = 250;
#endif
	const std::filesystem::path file = folder / std::string(length, 'n');
	ASSERT_TRUE(writeSharedFile(file, "one").ok());
	std::string text;
	ASSERT_TRUE(readSharedFile(file, text));
	EXPECT_EQ(text, "one");
	std::filesystem::remove_all(folder);
}

TEST(SharedFile, AWriteTakesThePlaceOfTheOldContent)
{
	const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("ofxgrip-sharedfile-write-" + ofxgrip::testing::currentTestTag());
	std::filesystem::remove_all(folder);
	std::filesystem::create_directories(folder);
	const std::filesystem::path file = folder / "text";
	ASSERT_TRUE(writeSharedFile(file, "one").ok());
	ASSERT_TRUE(writeSharedFile(file, "two").ok());
	std::string text;
	ASSERT_TRUE(readSharedFile(file, text));
	EXPECT_EQ(text, "two");
	EXPECT_FALSE(writeSharedFile(folder / "missing" / "text", "three").ok());
#if !defined(_WIN32)
	{
		const ofxgrip::testing::FullDisk full;
		EXPECT_FALSE(writeSharedFile(file, std::string(2000, 'x')).ok());
	}
	ASSERT_TRUE(readSharedFile(file, text));
	EXPECT_EQ(text, "two");
#endif
	// No attempt leaves a file of its own.
	EXPECT_EQ(std::distance(std::filesystem::directory_iterator(folder), std::filesystem::directory_iterator()), 1);
	std::filesystem::remove_all(folder);
}
