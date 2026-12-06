// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Loads two bundles that compile the same Objective-C class and checks that each defines it
// under its own prefix.
#include <ofxgrip/core/MacClassNames.hpp>

#include <gtest/gtest.h>

#include <dlfcn.h>
#include <objc/runtime.h>

#include <cstdlib>
#include <string>
#include <vector>

using namespace ofxgrip;

namespace {

struct LoadedImage {
	void* handle{nullptr};
	std::vector<std::string> classes;
};

LoadedImage load(const char* binary)
{
	LoadedImage image;
	image.handle = dlopen(binary, RTLD_NOW | RTLD_LOCAL);
	if (image.handle == nullptr) {
		return image;
	}
	Dl_info info{};
	void* entry = dlsym(image.handle, "OfxGetPlugin");
	if (entry == nullptr || dladdr(entry, &info) == 0 || info.dli_fname == nullptr) {
		return image;
	}
	unsigned count = 0;
	const char** names = objc_copyClassNamesForImage(info.dli_fname, &count);
	for (unsigned i = 0; i < count; ++i) {
		image.classes.emplace_back(names[i]);
	}
	std::free(static_cast<void*>(names));
	return image;
}

}  // namespace

TEST(MacClassPrefix, TwoBundlesDefineTheSameClassUnderTheirOwnPrefixes)
{
	const std::string prefixA = OFXGRIP_PROBE_A_PREFIX;
	const std::string prefixB = OFXGRIP_PROBE_B_PREFIX;
	ASSERT_NE(prefixA, prefixB);
	EXPECT_EQ(prefixA, macClassPrefixFor("com.belisoful.ofxgrip.test.classprobea", OFXGRIP_PROBE_VERSION));

	const LoadedImage a = load(OFXGRIP_PROBE_A_BINARY);
	const LoadedImage b = load(OFXGRIP_PROBE_B_BINARY);
	ASSERT_NE(a.handle, nullptr) << dlerror();
	ASSERT_NE(b.handle, nullptr) << dlerror();
	ASSERT_FALSE(a.classes.empty());
	ASSERT_FALSE(b.classes.empty());
	for (const std::string& name : a.classes) {
		EXPECT_EQ(name.rfind(prefixA, 0), 0u) << name;
	}
	for (const std::string& name : b.classes) {
		EXPECT_EQ(name.rfind(prefixB, 0), 0u) << name;
	}

	Class probeA = objc_getClass((prefixA + "OGClassProbe").c_str());
	Class probeB = objc_getClass((prefixB + "OGClassProbe").c_str());
	ASSERT_NE(probeA, nullptr);
	ASSERT_NE(probeB, nullptr);
	EXPECT_NE(probeA, probeB);
	EXPECT_EQ(objc_getClass("OGClassProbe"), nullptr) << "no bundle defines the bare name";
}
