// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/TextSearch.hpp>

#include <gtest/gtest.h>

#include <string>

using namespace ofxgrip;

TEST(TextSearch, IgnoresCaseAndAccents)
{
	EXPECT_EQ(foldedText("Crème BRÛLÉE"), "creme brulee");
	EXPECT_EQ(foldedText("ÀÿÑñÇŠžŁőİı"), "aynncszloii");
	EXPECT_EQ(foldedText("Cre\xCC\x80me"), "creme");
	EXPECT_EQ(foldedText("ΆΛΦΑ Σίσυφος"), "αλφα σισυφοσ");
	EXPECT_EQ(foldedText("ЁЛКА Й"), "елка и");
	EXPECT_EQ(foldedText("ÆØŒĲ"), "æoœĳ");
	EXPECT_EQ(foldedText("×÷ß 光 🎬"), "×÷ß 光 🎬");
}

TEST(TextSearch, FindsAPartOfTheText)
{
	EXPECT_TRUE(textContains("Warm Crème", "creme"));
	EXPECT_TRUE(textContains("Warm Creme", "CRÈME"));
	EXPECT_TRUE(textContains("Warm Creme", "  m c\t"));
	EXPECT_TRUE(textContains("Warm", ""));
	EXPECT_TRUE(textContains("", " "));
	EXPECT_FALSE(textContains("Warm", "cold"));
	EXPECT_FALSE(textContains("", "a"));
}

TEST(TextSearch, BrokenTextIsSafe)
{
	const std::string broken = "a\xC3";
	EXPECT_EQ(foldedText(broken), "a\xEF\xBF\xBD");
	EXPECT_EQ(foldedText("\xF0\x9F" "B"), "\xEF\xBF\xBD" "b");
	EXPECT_EQ(foldedText("\xFF\x80Z"), "\xEF\xBF\xBD\xEF\xBF\xBDz");
}
