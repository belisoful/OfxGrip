// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/CurveSetEditor.hpp>

#include <gtest/gtest.h>

#include <vector>

using namespace ofxgrip;

namespace {

class CurveSetEditorTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		editor.setSize(editor.preferredSize(208));
		editor.onEdit = [this](const CurveSet& set) { edits.push_back(set); };
		editor.onCommit = [this](const CurveSet& set) { commits.push_back(set); };
		RecordingDrawKit kit;
		editor.draw(kit);
	}
	/*! A curve position of a strip, in the whole view. */
	ViewMouse at(std::size_t strip, Point2D curvePoint, int clicks = 1)
	{
		const RectD b = editor.stripBounds(strip);
		const Point2D p = editor.editor(strip).viewPoint(curvePoint);
		return {{b.x1 + p.x, b.y1 + p.y}, {}, clicks};
	}

	const std::vector<CurveChannel> channels{{"luma", "Luma"}, {"red", "Red"}, {"hue", "Hue vs Hue", CurveRole::Shift, CurveDomain::Circular}};
	CurveSetEditor editor{channels};
	std::vector<CurveSet> edits;
	std::vector<CurveSet> commits;
};

}  // namespace

TEST_F(CurveSetEditorTest, StripsStackFromTheTopAtTheirPreferredHeight)
{
	EXPECT_EQ(editor.count(), 3u);
	EXPECT_EQ(editor.size(), (WindowSize{208, 282}));
	EXPECT_EQ(editor.stripBounds(0), (RectD{0, 194, 208, 266}));
	EXPECT_EQ(editor.stripBounds(2), (RectD{0, 6, 208, 78}));
	EXPECT_EQ(editor.editor(2).curve(), CurveData::identity(CurveRole::Shift, CurveDomain::Circular));
}

TEST_F(CurveSetEditorTest, AnEditStoresOnlyItsChannel)
{
	editor.mouseDown(at(1, {0.25, 0.75}));
	EXPECT_EQ(edits.size(), 1u);
	editor.mouseUp(at(1, {0.25, 0.75}));
	ASSERT_EQ(commits.size(), 1u);
	EXPECT_EQ(commits[0].keys(), std::vector<std::string>{"red"});
	EXPECT_EQ(*commits[0].curve("red"), editor.editor(1).curve());
}

TEST_F(CurveSetEditorTest, ADragStaysWithTheStripItBeganIn)
{
	editor.mouseDown(at(1, {0.25, 0.75}));
	editor.mouseDragged(at(1, {0.25, 1.3}));
	EXPECT_EQ(editor.editor(0).curve().points().size(), 2u);
	EXPECT_NEAR(editor.editor(1).curve().points()[1].y, 1.0, 1e-9);
	editor.mouseUp(at(0, {0.5, 0.5}));
	EXPECT_EQ(commits.size(), 1u);
}

TEST_F(CurveSetEditorTest, AChannelResetToNeutralLeavesTheSet)
{
	editor.mouseDown(at(1, {0.25, 0.75}));
	editor.mouseUp(at(1, {0.25, 0.75}));
	editor.mouseDown(at(1, {0.5, 0.2}, 2));
	EXPECT_TRUE(editor.curves().empty());
	EXPECT_EQ(commits.size(), 2u);
}

TEST_F(CurveSetEditorTest, SettingCurvesReportsNothingAndKeepsUnknownChannels)
{
	CurveSet set;
	const std::vector<Point2D> points{{0, 0.5}, {1, 1}};
	set.setCurve("red", CurveData(points, CurveRole::Remap, CurveDomain::Linear));
	set.setCurve("later", CurveData(points, CurveRole::Remap, CurveDomain::Linear));
	editor.setCurves(set);
	EXPECT_TRUE(edits.empty());
	EXPECT_TRUE(commits.empty());
	EXPECT_EQ(editor.editor(1).curve().points(), points);
	editor.mouseDown(at(0, {0.5, 0.9}));
	editor.mouseUp(at(0, {0.5, 0.9}));
	EXPECT_EQ(commits.at(0).keys(), (std::vector<std::string>{"later", "luma", "red"}));
	editor.setCurves({});
	EXPECT_TRUE(editor.editor(1).curve().isIdentity());
}

TEST_F(CurveSetEditorTest, KeysGoToTheStripLastClicked)
{
	EXPECT_FALSE(editor.keyDown(kOverlayKeyDelete, {}));
	editor.mouseDown(at(1, {0.25, 0.75}));
	editor.mouseUp(at(1, {0.25, 0.75}));
	EXPECT_TRUE(editor.keyDown(kOverlayKeyDelete, {}));
	EXPECT_TRUE(editor.curves().empty());
}

TEST_F(CurveSetEditorTest, TheMenuAndTheHoverFollowTheMouse)
{
	EXPECT_EQ(editor.menu(at(0, {0, 0}).position).size(), 3u);
	EXPECT_EQ(editor.menu(at(0, {0.5, 0.1}).position).size(), 1u);
	EXPECT_TRUE(editor.menu({10, editor.stripBounds(0).y2 + 5}).empty());
	CurveEditorStyle style;
	style.readout = CurveReadout::SystemTooltip;
	style.readoutTrigger = CurveReadoutTrigger::ActiveAndHover;
	editor.editor(0).setStyle(style);
	editor.mouseMoved(at(0, {1, 1}));
	EXPECT_EQ(editor.toolTip(), "1.00, 1.00");
	editor.mouseMoved(at(1, {0.5, 0.5}));
	EXPECT_FALSE(editor.editor(0).readoutPoint());
	EXPECT_TRUE(editor.toolTip().empty());
}

TEST_F(CurveSetEditorTest, EachStripDrawsInItsOwnPlaceUnderItsLabel)
{
	RecordingDrawKit kit;
	int redraws = 0;
	editor.invalidate = [&] { ++redraws; };
	editor.setSize({300, 400});
	EXPECT_EQ(redraws, 1);
	editor.draw(kit);
	EXPECT_EQ(redraws, 1);
	std::vector<std::string> labels;
	std::vector<DrawRecord> curves;
	for (const DrawRecord& record : kit.records) {
		if (record.op == "text") {
			labels.push_back(record.text);
		} else if (record.op == "strip") {
			curves.push_back(record);
		}
	}
	EXPECT_EQ(labels, (std::vector<std::string>{"Luma", "Red", "Hue vs Hue"}));
	ASSERT_EQ(curves.size(), 3u);
	for (std::size_t i = 0; i < 3; ++i) {
		const RectD b = editor.stripBounds(i);
		for (const Point2D& p : curves[i].points) {
			EXPECT_GE(p.y, b.y1);
			EXPECT_LE(p.y, b.y2);
		}
	}
}

TEST_F(CurveSetEditorTest, NoChannelsIsAnEmptyView)
{
	CurveSetEditor empty{std::span<const CurveChannel>()};
	empty.setSize({100, 100});
	RecordingDrawKit kit;
	empty.draw(kit);
	EXPECT_TRUE(kit.records.empty());
	empty.mouseDown({{5, 5}, {}, 1});
	empty.mouseDragged({{6, 6}, {}, 1});
	empty.mouseUp({{6, 6}, {}, 1});
	EXPECT_TRUE(empty.menu({5, 5}).empty());
}
