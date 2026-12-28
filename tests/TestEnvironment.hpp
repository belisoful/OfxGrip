// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Portable environment-variable helpers for tests: POSIX has setenv and unsetenv, MSVC has
// _putenv_s. `useBuildTreeFolders` keeps a test program out of the developer's own folders.
#pragma once

#include <gtest/gtest.h>

#include <clocale>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

#if !defined(_WIN32)
#include <csignal>
#include <sys/resource.h>
#endif

namespace ofxgrip::testing {

inline void setTestEnv(const char* name, const char* value)
{
#if defined(_WIN32)
	_putenv_s(name, value);
#else
	setenv(name, value, 1);
#endif
}

/*! Sets a variable to a path with any characters. */
inline void setTestEnvPath(const char* name, const std::filesystem::path& value)
{
#if defined(_WIN32)
	_wputenv_s(std::filesystem::path(name).c_str(), value.c_str());
#else
	setenv(name, value.c_str(), 1);
#endif
}

inline void unsetTestEnv(const char* name)
{
#if defined(_WIN32)
	_putenv_s(name, "");
#else
	unsetenv(name);
#endif
}

/*! The build folder of the running test program. */
inline std::string& testBuildRoot()
{
	static std::string root;
	return root;
}

/*! Points the log, support, and cache folders at `<root>/test-logs`, `<root>/test-support`, and
    `<root>/test-cache`. A variable the caller's environment already sets is kept. A test
    program calls this first in `main`, before any OfxGrip code reads the variables. */
inline void useBuildTreeFolders(const char* root)
{
	testBuildRoot() = root;
	const auto point = [root](const char* name, const char* folder) {
		const char* current = std::getenv(name);
		if (current == nullptr || *current == '\0') {
			setTestEnv(name, (std::string(root) + "/" + folder).c_str());
		}
	};
	point("OFXGRIP_LOG_DIR", "test-logs");
	point("OFXGRIP_SUPPORT_DIR", "test-support");
	point("OFXGRIP_CACHE_DIR", "test-cache");
}

/*! Eight hex digits that are the same on every run of the running test and differ between
    tests and between build folders. ctest runs each test in its own process and runs several at
    once, and the Full Check runs several builds at once, so a temporary folder named with the tag
    belongs to one test of one build and no other test removes it. */
inline std::string currentTestTag()
{
	const ::testing::TestInfo* info = ::testing::UnitTest::GetInstance()->current_test_info();
	const std::string name = testBuildRoot() + "|" + (info != nullptr ? std::string(info->test_suite_name()) + "." + info->name() : std::string("none"));
	std::uint32_t hash = 2166136261u;
	for (const char c : name) {
		hash = (hash ^ static_cast<unsigned char>(c)) * 16777619u;
	}
	char text[9];
	std::snprintf(text, sizeof text, "%08x", static_cast<unsigned>(hash));
	return text;
}

/*! Sets a process locale whose decimal separator is a comma while it lives, as a host can. */
class GermanNumbers {
public:
	GermanNumbers()
	{
		for (const char* name : {"de_DE.UTF-8", "de_DE.utf8", "German_Germany.1252"}) {
			active_ = active_ || std::setlocale(LC_NUMERIC, name) != nullptr;
		}
	}
	~GermanNumbers() { std::setlocale(LC_NUMERIC, "C"); }
	GermanNumbers(const GermanNumbers&) = delete;
	GermanNumbers& operator=(const GermanNumbers&) = delete;
	/*! Whether the system has the locale. */
	bool active() const noexcept { return active_; }

private:
	bool active_{false};
};

#if !defined(_WIN32)
/*! Stops every file of the process at 512 bytes while it lives, as a full disk does. */
class FullDisk {
public:
	FullDisk()
	{
		std::signal(SIGXFSZ, SIG_IGN);
		getrlimit(RLIMIT_FSIZE, &before_);
		rlimit small = before_;
		small.rlim_cur = 512;
		setrlimit(RLIMIT_FSIZE, &small);
	}
	~FullDisk() { setrlimit(RLIMIT_FSIZE, &before_); }
	FullDisk(const FullDisk&) = delete;
	FullDisk& operator=(const FullDisk&) = delete;

private:
	rlimit before_{};
};
#endif

}  // namespace ofxgrip::testing
