// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/HistogramEditor.hpp>

#include <gtest/gtest.h>

#include <limits>
#include <string>
#include <vector>

using namespace ofxgrip;

namespace {

/*! An editor whose graph is 200 points wide. */
class HistogramEditorTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		editor.setSize({220, 200});
		editor.onEdit = [this](const HistogramLevels& l) { edits.push_back(l); };
		editor.onCommit = [this](const HistogramLevels& l) { commits.push_back(l); };
	}
	void press(HistogramLevel level, int clicks = 1) { editor.mouseDown({editor.markerPosition(level), {}, clicks}); }
	void drag(double fraction, OverlayModifiers modifiers = {}) { editor.mouseDragged({{editor.graphBounds().x1 + fraction * 200, 0}, modifiers, 1}); }
	void release() { editor.mouseUp({}); }
	const ChannelLevels& levels() const { return editor.levels().channel(editor.channel()); }

	HistogramEditor editor;
	std::vector<HistogramLevels> edits;
	std::vector<HistogramLevels> commits;
};

}  // namespace

TEST_F(HistogramEditorTest, ADragSetsALevelAndCommitsOnce)
{
	press(HistogramLevel::BlackIn);
	drag(0.1);
	drag(0.2);
	EXPECT_EQ(edits.size(), 2u);
	release();
	ASSERT_EQ(commits.size(), 1u);
	EXPECT_NEAR(levels().blackIn, 0.2, 1e-9);
	press(HistogramLevel::WhiteOut);
	drag(0.6);
	release();
	EXPECT_NEAR(levels().whiteOut, 0.6, 1e-9);
	EXPECT_EQ(levels().whiteIn, 1);
}

TEST_F(HistogramEditorTest, APressThatMovesNothingReportsNothing)
{
	press(HistogramLevel::Gamma);
	release();
	release();
	EXPECT_TRUE(edits.empty());
	EXPECT_TRUE(commits.empty());
}

TEST_F(HistogramEditorTest, TheGammaMarkerIsTheInputThatComesOutHalfway)
{
	press(HistogramLevel::Gamma);
	drag(0.25);
	release();
	EXPECT_NEAR(levels().gamma, 2, 1e-9);
	EXPECT_NEAR(levels().apply(0.25), 0.5, 1e-9);
	// It keeps its gamma as the input range moves.
	press(HistogramLevel::BlackIn);
	drag(0.5);
	release();
	EXPECT_NEAR(levels().gamma, 2, 1e-9);
	EXPECT_NEAR(editor.markerPosition(HistogramLevel::Gamma).x, editor.graphBounds().x1 + 200 * 0.625, 1e-6);
}

TEST_F(HistogramEditorTest, ADragHoldsGammaAndTheInputRangeToTheirLimits)
{
	press(HistogramLevel::Gamma);
	drag(-3);
	EXPECT_NEAR(levels().gamma, HistogramEditor::kMaxGamma, 1e-9);
	drag(3);
	EXPECT_NEAR(levels().gamma, HistogramEditor::kMinGamma, 1e-9);
	release();
	press(HistogramLevel::BlackIn);
	drag(2);
	EXPECT_NEAR(levels().blackIn, 1 - HistogramEditor::kMinInputRange, 1e-9);
}

TEST_F(HistogramEditorTest, TheOutputLevelsMayCross)
{
	press(HistogramLevel::BlackOut);
	drag(0.9);
	release();
	press(HistogramLevel::WhiteOut);
	drag(0);
	release();
	press(HistogramLevel::BlackOut);
	drag(1);
	release();
	EXPECT_NEAR(levels().apply(0.2), 0.8, 1e-9);
	EXPECT_GT(editor.markerPosition(HistogramLevel::BlackOut).x, editor.markerPosition(HistogramLevel::WhiteOut).x);
}

TEST_F(HistogramEditorTest, AltSlowsADrag)
{
	OverlayModifiers alt;
	alt.set(OverlayModifier::Alt);
	press(HistogramLevel::BlackIn);
	drag(0.5, alt);
	EXPECT_NEAR(levels().blackIn, 0.05, 1e-9);
}

TEST_F(HistogramEditorTest, EachChannelHasItsOwnLevels)
{
	const RectD red = editor.channelBounds(HistogramChannel::Red);
	editor.mouseDown({{(red.x1 + red.x2) / 2, (red.y1 + red.y2) / 2}, {}, 1});
	release();
	EXPECT_EQ(editor.channel(), HistogramChannel::Red);
	EXPECT_TRUE(commits.empty());
	press(HistogramLevel::WhiteIn);
	drag(0.5);
	release();
	EXPECT_NEAR(editor.levels().channel(HistogramChannel::Red).whiteIn, 0.5, 1e-9);
	EXPECT_EQ(editor.levels().channel(HistogramChannel::RGB), ChannelLevels{});
}

TEST_F(HistogramEditorTest, ADoubleClickAndTheMenuPutLevelsBack)
{
	HistogramLevels set;
	set.channel(HistogramChannel::RGB) = {0.2, 0.1, 0.8, 0.9, 2};
	set.channel(HistogramChannel::Blue).gamma = 3;
	editor.setLevels(set);
	press(HistogramLevel::WhiteIn, 2);
	release();
	EXPECT_EQ(levels().whiteIn, 1);
	EXPECT_EQ(levels().blackIn, 0.2);
	ASSERT_EQ(commits.size(), 1u);
	std::vector<ViewMenuItem> rows = editor.menu({0, 0});
	ASSERT_EQ(rows.size(), 2u);
	EXPECT_EQ(rows[0].title, "Reset RGB");
	rows[0].action();
	EXPECT_EQ(levels(), ChannelLevels{});
	EXPECT_EQ(editor.levels().channel(HistogramChannel::Blue).gamma, 3);
	rows[1].action();
	EXPECT_EQ(editor.levels(), HistogramLevels{});
	EXPECT_EQ(commits.size(), 3u);
	EXPECT_FALSE(editor.menu({0, 0})[1].enabled);
}

TEST_F(HistogramEditorTest, TheTallestBarFillsTheGraph)
{
	const auto bars = [&] {
		RecordingDrawKit kit;
		editor.draw(kit);
		std::vector<double> tops;
		const RectD graph = editor.graphBounds();
		for (const DrawRecord& record : kit.records) {
			if (record.op == "rect" && record.points[0].y == graph.y1 && record.points[1].x - record.points[0].x < 199) {
				tops.push_back((record.points[1].y - graph.y1) / (graph.y2 - graph.y1));
			}
		}
		return tops;
	};
	EXPECT_TRUE(bars().empty());
	editor.setDistribution(HistogramChannel::RGB, {10, 0, 40, std::numeric_limits<float>::quiet_NaN(), 20});
	const std::vector<double> tops = bars();
	ASSERT_EQ(tops.size(), 3u);
	EXPECT_NEAR(tops[0], 0.25, 1e-6);
	EXPECT_NEAR(tops[1], 1, 1e-6);
	EXPECT_NEAR(tops[2], 0.5, 1e-6);
	editor.setChannel(HistogramChannel::Green);
	EXPECT_TRUE(bars().empty());
}

TEST_F(HistogramEditorTest, LevelsOutsideTheGraphAndAnUnsizedViewAreSafe)
{
	HistogramLevels wide;
	wide.channel(HistogramChannel::RGB) = {-1, 0, 3, 1, 0};
	editor.setLevels(wide);
	EXPECT_EQ(editor.markerPosition(HistogramLevel::BlackIn).x, editor.graphBounds().x1);
	EXPECT_EQ(editor.markerPosition(HistogramLevel::WhiteIn).x, editor.graphBounds().x2);
	RecordingDrawKit kit;
	editor.draw(kit);
	HistogramEditor empty;
	empty.draw(kit);
	empty.mouseDown({{10, 17}, {}, 1});
	empty.mouseDragged({{30, 17}, {}, 1});
	empty.mouseUp({});
	EXPECT_EQ(empty.levels(), HistogramLevels{});
}
