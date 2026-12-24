// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The baseline: what each test plug-in declares, does, saves, and renders under every host
// profile, compared with the record checked in under `records/`. `--record` rewrites the records
// and writes a saved project that does not exist yet. It never rewrites a saved project.
// `--folder <path>` uses another copy of this folder, for a trial recording.
#include "BaselineSession.hpp"

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>

namespace ofxgrip::baseline {

/*! Names the plug-in in a failure. */
void PrintTo(const BaselinePlugin& plugin, std::ostream* out)
{
	*out << plugin.name;
}

namespace {

bool recording = false;

std::string readFile(const std::filesystem::path& file)
{
	std::ifstream in(file, std::ios::binary);
	std::ostringstream text;
	text << in.rdbuf();
	return text.str();
}

void writeFile(const std::filesystem::path& file, const std::string& text)
{
	std::filesystem::create_directories(file.parent_path());
	std::ofstream(file, std::ios::binary) << text;
}

class Baseline : public ::testing::TestWithParam<BaselinePlugin> {};

}  // namespace

TEST_P(Baseline, MatchesTheRecord)
{
	const BaselinePlugin& plugin = GetParam();
	const std::vector<std::pair<std::string, minihost::HostOptions>> profiles{
	    {"spec", minihost::HostOptions::spec()},
	    {"resolve21", minihost::HostOptions::resolve21()},
	    {"nuke", minihost::HostOptions::nuke()},
	    {"natron", minihost::HostOptions::natron()},
	};
	const auto run = [&](Record& record, bool saveProjects) {
		for (const auto& [name, options] : profiles) {
			Session session(plugin, name, options, record);
			session.run();
			if (saveProjects && !std::filesystem::exists(session.projectFile())) {
				writeFile(session.projectFile(), session.savedProject());
			}
		}
	};
	if (recording) {
		Record first;
		run(first, true);
	}
	Record record;
	run(record, false);
	ASSERT_FALSE(HasFatalFailure());
	const std::filesystem::path file = std::filesystem::path(baselineFolder()) / "records" / (plugin.name + ".txt");
	const std::string actual = record.text();
	if (recording) {
		writeFile(file, actual);
		return;
	}
	const std::filesystem::path written = std::filesystem::path(OFXGRIP_TEST_ROOT) / "baseline" / (plugin.name + ".txt");
	writeFile(written, actual);
	const std::vector<std::string> found = differences(readFile(file), actual);
	std::string report;
	for (const std::string& line : found) {
		report += line + "\n";
	}
	EXPECT_TRUE(found.empty()) << "Expected " << file.string() << "\nActual   " << written.string() << "\n" << report;
}

INSTANTIATE_TEST_SUITE_P(Plugins, Baseline, ::testing::ValuesIn(baselinePlugins()), [](const auto& plugin) { return plugin.param.name; });

TEST(BaselineRecord, APixelRowMatchesWithinTheToleranceAndNothingElseDoes)
{
	const std::string expected = "@@ profile spec\n# render\n  px y0 100,200*3 5,5\n  value 0.5\n";
	EXPECT_TRUE(differences(expected, "@@ profile spec\r\n# render\r\n  px y0 101,199 100,200*2 6,4\r\n  value 0.5\r\n").empty());
	EXPECT_EQ(differences(expected, "@@ profile spec\n# render\n  px y0 110,200*3 5,5\n  value 0.5\n").size(), 2u);
	EXPECT_EQ(differences(expected, "@@ profile spec\n# render\n  px y0 100,200*3 5,5\n  value 0.501\n").size(), 2u);
	const std::vector<std::string> added = differences(expected, "@@ profile spec\n# render\n  new\n  px y0 100,200*3 5,5\n  value 0.5\n");
	EXPECT_EQ(added, (std::vector<std::string>{"@@ profile spec # render: +   new"}));
	EXPECT_EQ(differences(expected, "").size(), 4u);
}

}  // namespace ofxgrip::baseline

int main(int argc, char** argv)
{
	ofxgrip::testing::useBuildTreeFolders(OFXGRIP_TEST_ROOT);
	::testing::InitGoogleTest(&argc, argv);
	for (int i = 1; i < argc; ++i) {
		const std::string_view argument(argv[i]);
		if (argument == "--record") {
			ofxgrip::baseline::recording = true;
		} else if (argument == "--folder" && i + 1 < argc) {
			ofxgrip::baseline::baselineFolder() = argv[++i];
		}
	}
	return RUN_ALL_TESTS();
}
