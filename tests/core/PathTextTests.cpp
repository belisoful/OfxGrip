// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/PathText.hpp>

#include <gtest/gtest.h>

using namespace ofxgrip;

TEST(PathText, KeepsCharactersOutsideTheCodePage)
{
	const std::string name = "\xD0\x96\xE6\x97\xA5.txt";
	const std::filesystem::path path = pathFromText(name);
	EXPECT_EQ(pathText(path), name);
	EXPECT_EQ(pathText(path.stem()) + pathText(path.extension()), name);
	EXPECT_EQ(pathText(std::filesystem::path()), "");
	EXPECT_TRUE(pathFromText("").empty());
}

#if defined(_WIN32)
TEST(PathText, ReadsHalfACharacterAsAReplacement)
{
	EXPECT_EQ(pathText(std::filesystem::path(std::wstring(L"a") + wchar_t(0xD800) + L"b")), "a\xEF\xBF\xBD" "b");
}
#endif
