// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/FontCatalog.hpp>

#include <gtest/gtest.h>

#include <algorithm>

using namespace ofxgrip;

namespace {

std::vector<std::string> fixedFamilies()
{
	return {"Zapfino", "avenir", "Avenir", "", "Courier", "Zapfino"};
}

}  // namespace

TEST(FontCatalog, NormalizingSortsIgnoringCaseAndDropsEmptyAndRepeatedNames)
{
	const std::vector<std::string> names = normalizedFontFamilies(fixedFamilies());
	EXPECT_EQ(names, (std::vector<std::string>{"Avenir", "avenir", "Courier", "Zapfino"}));
}

TEST(FontCatalog, AProviderReplacesTheSystemListUntilCleared)
{
	setFontCatalogProvider(fixedFamilies);
	EXPECT_EQ(systemFontFamilies(), (std::vector<std::string>{"Avenir", "avenir", "Courier", "Zapfino"}));
	setFontCatalogProvider(nullptr);
	const std::vector<std::string> system = systemFontFamilies();
	EXPECT_EQ(system, normalizedFontFamilies(system));
}

#if defined(__APPLE__) || defined(_WIN32)
TEST(FontCatalog, TheSystemListsItsFamilies)
{
	const std::vector<std::string> system = systemFontFamilies();
	ASSERT_FALSE(system.empty());
#if defined(__APPLE__)
	EXPECT_NE(std::find(system.begin(), system.end(), "Helvetica"), system.end());
	EXPECT_TRUE(std::none_of(system.begin(), system.end(), [](const std::string& name) { return name.front() == '.'; }));
#else
	EXPECT_NE(std::find(system.begin(), system.end(), "Arial"), system.end());
	EXPECT_TRUE(std::none_of(system.begin(), system.end(), [](const std::string& name) { return name.front() == '@'; }));
#endif
}
#endif

#if defined(_WIN32)
TEST(FontCatalog, WindowsLeavesOutRasterAndVectorFonts)
{
	const std::vector<std::string> system = systemFontFamilies();
	EXPECT_NE(std::find(system.begin(), system.end(), "Consolas"), system.end());
	for (const char* legacy : {"Courier", "Fixedsys", "Modern", "MS Sans Serif", "MS Serif", "Roman", "Script", "Small Fonts", "System", "Terminal"}) {
		EXPECT_EQ(std::find(system.begin(), system.end(), legacy), system.end()) << legacy;
	}
}
#endif
