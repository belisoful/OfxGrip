// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/TrackerOptionsEditor.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

using namespace ofxgrip;

namespace {

class TrackerOptionsEditorTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		editor.setSize(TrackerOptionsEditor::kPreferredSize);
		editor.invalidate = [this] { ++redraws; };
		editor.onCommit = [this](const TrackerOptions& o) { commits.push_back(o); };
	}
	void press(TrackerOptionRow row, std::size_t button)
	{
		const RectD r = editor.buttonBounds(row, button);
		editor.mouseDown({{(r.x1 + r.x2) / 2, (r.y1 + r.y2) / 2}, {}, 1});
	}
	bool draws(const std::string& text)
	{
		RecordingDrawKit kit;
		editor.draw(kit);
		return std::any_of(kit.records.begin(), kit.records.end(), [&](const DrawRecord& r) { return r.text == text; });
	}

	TrackerOptionsEditor editor;
	std::vector<TrackerOptions> commits;
	int redraws{0};
};

}  // namespace

TEST_F(TrackerOptionsEditorTest, EachRowSetsItsOptionAlone)
{
	TrackerOptions expected;
	press(TrackerOptionRow::Shape, 1);
	expected.shape = TrackerShape::Quadrilateral;
	EXPECT_EQ(editor.options(), expected);
	press(TrackerOptionRow::Behavior, 0);
	expected.behavior = TrackerBehavior::PositionOnly;
	EXPECT_EQ(editor.options(), expected);
	press(TrackerOptionRow::Resolution, 1);
	expected.resolution = TrackerResolution::Half;
	EXPECT_EQ(editor.options(), expected);
	press(TrackerOptionRow::Smoothing, 1);
	expected.smoothing = 1;
	ASSERT_EQ(commits.size(), 4u);
	EXPECT_EQ(commits.back(), expected);
}

TEST_F(TrackerOptionsEditorTest, APressThatChangesNothingReportsNothing)
{
	press(TrackerOptionRow::Shape, 0);
	press(TrackerOptionRow::Smoothing, 0);
	editor.mouseDown({{1, 1}, {}, 1});
	EXPECT_TRUE(commits.empty());
	EXPECT_EQ(redraws, 0);
}

TEST_F(TrackerOptionsEditorTest, SmoothingStopsAtItsLimits)
{
	for (int i = 0; i < 15; ++i) {
		press(TrackerOptionRow::Smoothing, 1);
	}
	EXPECT_EQ(editor.options().smoothing, TrackerOptionsEditor::kMaxSmoothing);
	EXPECT_EQ(commits.size(), 10u);

	// A greater value from elsewhere stays until a press lowers it.
	ObjectTrackerData data;
	data.smoothing = 25;
	editor.setData(data);
	EXPECT_TRUE(draws("25"));
	press(TrackerOptionRow::Smoothing, 1);
	EXPECT_EQ(editor.options().smoothing, 25);
	press(TrackerOptionRow::Smoothing, 0);
	EXPECT_EQ(editor.options().smoothing, TrackerOptionsEditor::kMaxSmoothing);
	data.smoothing = -3;
	editor.setData(data);
	press(TrackerOptionRow::Smoothing, 1);
	EXPECT_EQ(editor.options().smoothing, 1);
}

TEST_F(TrackerOptionsEditorTest, AnEditKeepsSamplesTheAnalysisWroteSince)
{
	ObjectTrackerData stored;
	stored.label = "Face";
	stored.initialBox = {0.1, 0.2, 0.3, 0.4};
	stored.centerParameter = 7;
	editor.setData(stored);
	stored.setSample(3, {});
	ObjectTrackerData expected = stored;
	expected.resolution = TrackerResolution::Half;
	editor.onCommit = [&](const TrackerOptions& options) { options.applyTo(stored); };
	press(TrackerOptionRow::Resolution, 1);
	EXPECT_EQ(stored, expected);
}

TEST_F(TrackerOptionsEditorTest, TheStatusFollowsTheSamples)
{
	EXPECT_TRUE(draws("Not analyzed"));
	ObjectTrackerData data;
	data.setSample(0, {});
	editor.setData(data);
	EXPECT_EQ(editor.status(), "Tracked 1 frame");
	data.setSample(1, {});
	editor.setData(data);
	EXPECT_TRUE(draws("Tracked 2 frames"));
	EXPECT_EQ(redraws, 2);
	editor.setData(data);
	EXPECT_EQ(redraws, 2);
	EXPECT_TRUE(commits.empty());
}

TEST_F(TrackerOptionsEditorTest, TheMenuPutsTheOptionsBack)
{
	EXPECT_FALSE(editor.menu({}).front().enabled);
	press(TrackerOptionRow::Resolution, 1);
	const std::vector<ViewMenuItem> menu = editor.menu({});
	ASSERT_TRUE(menu.front().enabled);
	menu.front().action();
	EXPECT_EQ(editor.options(), TrackerOptions{});
	EXPECT_EQ(commits.size(), 2u);
}

TEST_F(TrackerOptionsEditorTest, EveryRowFitsThePreferredSize)
{
	RecordingDrawKit kit;
	editor.draw(kit);
	for (const DrawRecord& record : kit.records) {
		for (const Point2D& p : record.points) {
			EXPECT_GE(p.x, 0) << record.text;
			EXPECT_LE(p.x, editor.size().width) << record.text;
			EXPECT_GE(p.y, 0) << record.text;
			EXPECT_LE(p.y, editor.size().height) << record.text;
		}
	}
	EXPECT_GE(editor.buttonBounds(TrackerOptionRow::Smoothing, 0).y1, 30);
}
