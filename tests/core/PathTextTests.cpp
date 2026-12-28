// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/PathText.hpp>

#include <gtest/gtest.h>

#include <string>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace ofxgrip;
namespace fs = std::filesystem;

TEST(PathText, KeepsCharactersOutsideTheCodePage)
{
	const std::string name = "\xD0\x96\xE6\x97\xA5.txt";
	const std::filesystem::path path = pathFromText(name);
	EXPECT_EQ(pathText(path), name);
	EXPECT_EQ(pathText(path.stem()) + pathText(path.extension()), name);
	EXPECT_EQ(pathText(std::filesystem::path()), "");
	EXPECT_TRUE(pathFromText("").empty());
}

TEST(PathText, DamagedTextIsAPathToo)
{
	const fs::path path = pathFromText("a\xFF" "b");
#if defined(_WIN32)
	EXPECT_EQ(pathText(path), "a\xEF\xBF\xBD" "b");
#else
	EXPECT_EQ(pathText(path), "a\xFF" "b");
#endif
}

TEST(PathText, AHostsTextIsUtf8OrTheCodePage)
{
	const fs::path path = pathFromText("Pl\xC3\xBCgins");
	EXPECT_EQ(pathFromHostText("Pl\xC3\xBCgins"), path);
	EXPECT_EQ(pathFromHostText("Plugins"), fs::path("Plugins"));
	EXPECT_TRUE(pathFromHostText("").empty());
#if defined(_WIN32)
	if (GetACP() == 1252) {
		EXPECT_EQ(pathFromHostText("Pl\xFCgins"), path);
	}
#endif
}

#if defined(_WIN32)
TEST(PathText, ReadsHalfACharacterAsAReplacement)
{
	EXPECT_EQ(pathText(std::filesystem::path(std::wstring(L"a") + wchar_t(0xD800) + L"b")), "a\xEF\xBF\xBD" "b");
}
#endif
