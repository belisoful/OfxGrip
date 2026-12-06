// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/SharedFile.hpp>

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <fstream>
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
