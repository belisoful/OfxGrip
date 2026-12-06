// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/FolderWatcher.hpp>

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace ofxgrip;

namespace {

std::filesystem::path freshFolder()
{
	const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("ofxgrip-watch-" + ofxgrip::testing::currentTestTag());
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

/*! Waits up to five seconds for the count to pass `before`. */
bool changedSince(const std::atomic<int>& count, int before)
{
	for (int i = 0; i < 500 && count.load() <= before; ++i) {
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	return count.load() > before;
}

/*! Lets the events of earlier steps arrive, then reads the count. */
int settled(const std::atomic<int>& count)
{
	std::this_thread::sleep_for(std::chrono::milliseconds(300));
	return count.load();
}

}  // namespace

TEST(FolderWatcher, ReportsAFileAddedChangedRenamedAndRemoved)
{
	const std::filesystem::path dir = freshFolder();
	std::atomic<int> changes{0};
	std::unique_ptr<FolderWatch> watch = watchFolder(dir, [&changes]() { ++changes; });
	ASSERT_NE(watch, nullptr);
	EXPECT_TRUE(std::filesystem::equivalent(watch->folder(), dir));

	int before = settled(changes);
	writeText(dir / "a.fxpreset", "one");
	EXPECT_TRUE(changedSince(changes, before));

	before = settled(changes);
	writeText(dir / "a.fxpreset", "two, longer");
	EXPECT_TRUE(changedSince(changes, before));

	before = settled(changes);
	std::filesystem::rename(dir / "a.fxpreset", dir / "b.fxpreset");
	EXPECT_TRUE(changedSince(changes, before));

	before = settled(changes);
	std::filesystem::remove(dir / "b.fxpreset");
	EXPECT_TRUE(changedSince(changes, before));
}

TEST(FolderWatcher, StopsWhenTheWatchIsDestroyed)
{
	const std::filesystem::path dir = freshFolder();
	std::atomic<int> changes{0};
	std::unique_ptr<FolderWatch> watch = watchFolder(dir, [&changes]() {
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
		++changes;
	});
	ASSERT_NE(watch, nullptr);
	writeText(dir / "a.fxpreset", "one");
	ASSERT_TRUE(changedSince(changes, 0));
	watch.reset();
	const int after = changes.load();
	writeText(dir / "b.fxpreset", "two");
	std::this_thread::sleep_for(std::chrono::milliseconds(300));
	EXPECT_EQ(changes.load(), after);
}

TEST(FolderWatcher, WatchesNothingWithoutAFolderOrAHandler)
{
	const std::filesystem::path dir = freshFolder();
	EXPECT_EQ(watchFolder(dir / "missing", []() {}), nullptr);
	writeText(dir / "file.txt", "text");
	EXPECT_EQ(watchFolder(dir / "file.txt", []() {}), nullptr);
	EXPECT_EQ(watchFolder({}, []() {}), nullptr);
	EXPECT_EQ(watchFolder(dir, {}), nullptr);
}
