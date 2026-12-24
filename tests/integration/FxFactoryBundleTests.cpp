// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/FxFactoryLicensing.hpp>

#include <gtest/gtest.h>

#include <filesystem>

using namespace ofxgrip;

namespace {

/*! The bundle folder of a built plug-in binary: `<bundle>/Contents/MacOS/<name>.ofx`. */
std::filesystem::path bundleOf(const char* binary)
{
	return std::filesystem::path(binary).parent_path().parent_path().parent_path();
}

}  // namespace

TEST(FxFactoryBundle, TheFxFactoryOptionWritesTheUpdatePolicyTheProviderChecks)
{
	FxFactoryLicensingProvider provider(nullptr);
	EXPECT_TRUE(provider.hostConfigurationProblems(bundleOf(OFXGRIP_PROBE_B_BINARY)).empty());
	const std::vector<std::string> problems = provider.hostConfigurationProblems(bundleOf(OFXGRIP_PROBE_A_BINARY));
	ASSERT_EQ(problems.size(), 1u);
	EXPECT_NE(problems[0].find("NSUpdateSecurityPolicy"), std::string::npos);
}
