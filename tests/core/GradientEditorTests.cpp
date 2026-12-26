// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/GradientEditor.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

using namespace ofxgrip;

namespace {

constexpr RGBA kRed{1, 0, 0, 1};
constexpr RGBA kGreen{0, 1, 0, 1};
constexpr RGBA kBlue{0, 0, 1, 1};

OverlayModifiers with(OverlayModifier m)
{
	OverlayModifiers modifiers;
	modifiers.set(m);
	return modifiers;
}

/*! An editor whose ramp is 200 points wide, with red at 0, green at 0.5, and blue at 1. */
class GradientEditorTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		editor.macConvention = true;
		editor.setSize({220, 200});
		editor.setGradient(GradientData({{0, kRed, 0.5}, {0.5, kGreen, 0.5}, {1, kBlue, 0.5}}));
		editor.onEdit = [this](const GradientData& g) { edits.push_back(g); };
		editor.onCommit = [this](const GradientData& g) { commits.push_back(g); };
	}
	Point2D onStrip(double location) const
	{
		const RectD ramp = editor.rampBounds();
		return {ramp.x1 + location * (ramp.x2 - ramp.x1), editor.stopPosition(0).y};
	}
	void press(Point2D at, OverlayModifiers modifiers = {}, int clicks = 1) { editor.mouseDown({at, modifiers, clicks}); }
	void drag(Point2D at, OverlayModifiers modifiers = {}) { editor.mouseDragged({at, modifiers, 1}); }
	void release() { editor.mouseUp({}); }
	void choose(const std::string& title, Point2D at)
	{
		for (const ViewMenuItem& row : editor.menu(at)) {
			if (row.title == title) {
				ASSERT_TRUE(row.enabled);
				row.action();
				return;
			}
		}
		FAIL() << "no row " << title;
	}
	const std::vector<GradientStop>& stops() const { return editor.gradient().stops(); }

	GradientEditor editor;
	std::vector<GradientData> edits;
	std::vector<GradientData> commits;
};

}  // namespace

TEST_F(GradientEditorTest, ItStartsWithTheValueOfAnEmptyParameter)
{
	EXPECT_EQ(GradientEditor().gradient(), GradientData::blackToWhite());
}

TEST_F(GradientEditorTest, SettingAGradientReportsNoEditAndDropsAStaleSelection)
{
	press(onStrip(1));
	release();
	ASSERT_EQ(editor.selectedStop(), 2u);
	editor.setGradient(GradientData::blackToWhite());
	EXPECT_FALSE(editor.selectedStop());
	EXPECT_TRUE(edits.empty());
	EXPECT_TRUE(commits.empty());
}

TEST_F(GradientEditorTest, APressOnAStopSelectsItAndReportsNothing)
{
	// Off the center of the handle, which must not move the stop.
	press({onStrip(0.5).x + 3, onStrip(0.5).y});
	release();
	EXPECT_EQ(editor.selectedStop(), 1u);
	EXPECT_EQ(stops()[1].location, 0.5);
	EXPECT_TRUE(edits.empty());
	EXPECT_TRUE(commits.empty());
}

TEST_F(GradientEditorTest, ADragMovesAStopAndCommitsOnce)
{
	press(onStrip(0.5));
	drag(onStrip(0.6));
	drag(onStrip(0.75));
	EXPECT_EQ(edits.size(), 2u);
	EXPECT_TRUE(commits.empty());
	release();
	ASSERT_EQ(commits.size(), 1u);
	EXPECT_NEAR(commits[0].stops()[1].location, 0.75, 1e-9);
	release();
	EXPECT_EQ(commits.size(), 1u);
}

TEST_F(GradientEditorTest, AStopDraggedPastAnotherStaysSelected)
{
	press(onStrip(0));
	drag(onStrip(0.5));
	EXPECT_EQ(editor.selectedStop(), 0u);
	drag(onStrip(0.8));
	EXPECT_EQ(editor.selectedStop(), 1u);
	EXPECT_EQ(stops()[1].color, kRed);
	drag(onStrip(0.1));
	EXPECT_EQ(editor.selectedStop(), 0u);
	EXPECT_EQ(stops()[0].color, kRed);
}

TEST_F(GradientEditorTest, AltSlowsADrag)
{
	press(onStrip(0.5));
	drag(onStrip(0.7), with(OverlayModifier::Alt));
	EXPECT_NEAR(stops()[1].location, 0.52, 1e-9);
}

TEST_F(GradientEditorTest, AClickOnTheRampAddsAStopThatLeavesItsLookAlone)
{
	const RGBA before = editor.gradient().colorAt(0.25);
	const RectD ramp = editor.rampBounds();
	press({onStrip(0.25).x, (ramp.y1 + ramp.y2) / 2});
	release();
	ASSERT_EQ(stops().size(), 4u);
	EXPECT_EQ(editor.selectedStop(), 1u);
	EXPECT_EQ(stops()[1].color, before);
	EXPECT_EQ(commits.size(), 1u);
}

TEST_F(GradientEditorTest, ADragMovesAMidpointAndADoubleClickCentersIt)
{
	press(editor.midpointPosition(0));
	drag(onStrip(0.375));
	release();
	EXPECT_NEAR(stops()[0].midpoint, 0.75, 1e-9);
	EXPECT_EQ(stops().size(), 3u);
	press(editor.midpointPosition(0), {}, 2);
	release();
	EXPECT_EQ(stops()[0].midpoint, 0.5);
	EXPECT_EQ(commits.size(), 2u);
}

TEST_F(GradientEditorTest, TheSlidersSetTheSelectedStopsColor)
{
	ASSERT_TRUE(editor.showsSliders());
	const RectD alpha = editor.sliderBounds(3);
	const Point2D quarter{alpha.x1 + (alpha.x2 - alpha.x1) / 4, (alpha.y1 + alpha.y2) / 2};
	press(quarter);
	release();
	EXPECT_TRUE(commits.empty()) << "no stop is selected";
	press(onStrip(1));
	release();
	press(quarter);
	release();
	ASSERT_EQ(commits.size(), 1u);
	EXPECT_NEAR(stops()[2].color.a, 0.25, 1e-9);
	EXPECT_EQ(stops()[2].color.b, 1);
	press(quarter);
	drag({alpha.x2 + 500, quarter.y});
	EXPECT_EQ(stops()[2].color.a, 1);
}

TEST_F(GradientEditorTest, AShortViewHidesTheSliders)
{
	editor.setSize({220, 60});
	EXPECT_FALSE(editor.showsSliders());
	EXPECT_GT(editor.rampBounds().y2, editor.rampBounds().y1);
	press(onStrip(0));
	EXPECT_EQ(editor.selectedStop(), 0u);
}

TEST_F(GradientEditorTest, EachWayToRemoveAStopCommitsOnce)
{
	press(onStrip(0.5), with(OverlayModifier::Command));
	release();
	EXPECT_EQ(stops().size(), 2u);
	EXPECT_EQ(commits.size(), 1u);

	SetUp();
	press(onStrip(0.5));
	EXPECT_TRUE(editor.keyDown(kOverlayKeyDelete, {}));
	release();
	EXPECT_EQ(stops().size(), 2u);
	EXPECT_EQ(commits.size(), 2u);

	SetUp();
	press(onStrip(0.5));
	drag({onStrip(0.5).x, -60});
	drag({onStrip(0.7).x, -60});
	release();
	EXPECT_EQ(stops().size(), 2u);
	EXPECT_EQ(commits.size(), 3u);

	SetUp();
	choose("Delete Stop", onStrip(0.5));
	EXPECT_EQ(stops().size(), 2u);
	EXPECT_EQ(commits.size(), 4u);
}

TEST_F(GradientEditorTest, TheLastStopStays)
{
	editor.setGradient(GradientData({{0.5, kRed, 0.5}}));
	press(onStrip(0.5));
	EXPECT_FALSE(editor.keyDown(kOverlayKeyDelete, {}));
	drag({onStrip(0.5).x, -100});
	release();
	EXPECT_EQ(stops().size(), 1u);
	EXPECT_FALSE(editor.menu(onStrip(0.5)).front().enabled);
}

TEST_F(GradientEditorTest, ReversingMirrorsTheColors)
{
	editor.setGradient(GradientData({{0.1, kRed, 0.3}, {0.4, kGreen, 0.8}, {1, kBlue, 0.5}}));
	const GradientData before = editor.gradient();
	choose("Reverse Gradient", {0, 0});
	for (const double at : {0.05, 0.2, 0.45, 0.7, 0.95}) {
		const RGBA expected = before.colorAt(1 - at);
		const RGBA actual = editor.gradient().colorAt(at);
		EXPECT_NEAR(actual.r, expected.r, 1e-9) << at;
		EXPECT_NEAR(actual.g, expected.g, 1e-9) << at;
		EXPECT_NEAR(actual.b, expected.b, 1e-9) << at;
	}
}

TEST_F(GradientEditorTest, TheMenuDistributesAndResets)
{
	editor.setGradient(GradientData({{0.1, kRed, 0.5}, {0.2, kGreen, 0.5}, {0.3, kBlue, 0.5}}));
	choose("Distribute Stops Evenly", {0, 0});
	EXPECT_EQ(stops()[0].location, 0);
	EXPECT_EQ(stops()[1].location, 0.5);
	EXPECT_EQ(stops()[2].location, 1);
	choose("Reset Gradient", {0, 0});
	EXPECT_EQ(editor.gradient(), GradientData::blackToWhite());
	EXPECT_EQ(commits.size(), 2u);
	choose("Reset Gradient", {0, 0});
	EXPECT_EQ(commits.size(), 2u) << "nothing changed";
}

TEST_F(GradientEditorTest, AHandlerMaySetTheGradientItReceives)
{
	editor.onEdit = [this](const GradientData&) { editor.setGradient(GradientData::blackToWhite()); };
	press(onStrip(1));
	drag(onStrip(0.9));
	drag(onStrip(0.8));
	release();
	EXPECT_EQ(stops().size(), 2u);
}

TEST_F(GradientEditorTest, ItDrawsTheRampTheRenderSamples)
{
	RecordingDrawKit kit;
	editor.draw(kit);
	const RectD ramp = editor.rampBounds();
	const auto drawn = std::find_if(kit.records.begin(), kit.records.end(), [&](const DrawRecord& record) { return record.op == "image" && record.points[0].y == ramp.y1 && record.points[1].y == ramp.y2; });
	ASSERT_NE(drawn, kit.records.end());
	EXPECT_EQ(drawn->points[0].x, ramp.x1);
	EXPECT_EQ(drawn->points[1].x, ramp.x2);
	const ImageView pixels = drawn->image.view();
	ASSERT_EQ(pixels.desc.bounds.width(), 200);
	const RGBA expected = editor.gradient().colorAt(50.5 / 200);
	EXPECT_NEAR(readComponent(pixels.pixel(50, 0), BitDepth::UInt8, 0), expected.r * expected.a, 0.5 / 255);
	EXPECT_NEAR(readComponent(pixels.pixel(50, 0), BitDepth::UInt8, 1), expected.g * expected.a, 0.5 / 255);
	EXPECT_NEAR(readComponent(pixels.pixel(50, 0), BitDepth::UInt8, 3), expected.a, 0.5 / 255);
}

TEST_F(GradientEditorTest, AnUnsizedOrEmptyEditorIsSafe)
{
	GradientEditor empty;
	RecordingDrawKit kit;
	empty.draw(kit);
	empty.mouseDown({{0, 0}, {}, 1});
	empty.mouseDragged({{5, 5}, {}, 1});
	empty.mouseUp({});
	editor.setGradient(GradientData());
	editor.draw(kit);
	press(onStrip(0.5));
	release();
	EXPECT_EQ(stops().size(), 1u);
}
