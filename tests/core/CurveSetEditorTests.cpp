// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/CurveSetEditor.hpp>

#include <gtest/gtest.h>

#include <initializer_list>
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

	void addPoint(std::size_t strip, Point2D point)
	{
		editor.mouseDown(at(strip, point));
		editor.mouseUp(at(strip, point));
	}
	bool press(char key, std::initializer_list<OverlayModifier> held)
	{
		OverlayModifiers modifiers;
		for (const OverlayModifier modifier : held) {
			modifiers.set(modifier);
		}
		return editor.keyDown(key, modifiers);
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
	EXPECT_EQ(editor.menu(at(0, {0, 0}).position).size(), 6u);
	EXPECT_EQ(editor.menu(at(0, {0.5, 0.1}).position).size(), 4u);
	// Between the strips, only the rows of the whole set.
	EXPECT_EQ(editor.menu({10, editor.stripBounds(0).y2 + 5}).size(), 2u);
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

TEST_F(CurveSetEditorTest, UndoAndRedoWalkTheEditsOfEveryStrip)
{
	EXPECT_FALSE(editor.undo());
	addPoint(1, {0.25, 0.75});
	addPoint(0, {0.5, 0.2});
	const CurveSet both = editor.curves();
	int redraws = 0;
	editor.invalidate = [&] { ++redraws; };
	EXPECT_TRUE(editor.undo());
	EXPECT_GE(redraws, 1);
	EXPECT_FALSE(editor.editor(0).selectedPoint());
	EXPECT_EQ(editor.curves().keys(), std::vector<std::string>{"red"});
	EXPECT_TRUE(editor.editor(0).curve().isIdentity());
	EXPECT_TRUE(editor.undo());
	EXPECT_TRUE(editor.curves().empty());
	EXPECT_FALSE(editor.undo());
	EXPECT_TRUE(editor.redo());
	EXPECT_TRUE(editor.redo());
	EXPECT_FALSE(editor.redo());
	EXPECT_EQ(editor.curves(), both);
	EXPECT_EQ(editor.editor(0).curve(), *both.curve("luma"));
	// Two edits, two undos, and two redos, each committed once.
	ASSERT_EQ(commits.size(), 6u);
	EXPECT_TRUE(commits[3].empty());
	EXPECT_EQ(commits.back(), both);
}

TEST_F(CurveSetEditorTest, ADragIsOneUndoStepAndASelectionIsNone)
{
	editor.mouseDown(at(1, {0.25, 0.75}));
	editor.mouseDragged(at(1, {0.3, 0.6}));
	// The button is still down.
	EXPECT_FALSE(editor.canUndo());
	EXPECT_FALSE(editor.undo());
	editor.mouseDragged(at(1, {0.4, 0.6}));
	editor.mouseUp(at(1, {0.4, 0.6}));
	addPoint(1, {0.4, 0.6});
	EXPECT_EQ(commits.size(), 2u);
	EXPECT_TRUE(editor.undo());
	EXPECT_TRUE(editor.curves().empty());
	EXPECT_FALSE(editor.canUndo());
}

TEST_F(CurveSetEditorTest, AnEditAfterAnUndoDropsTheRedo)
{
	addPoint(1, {0.25, 0.75});
	editor.undo();
	EXPECT_TRUE(editor.canRedo());
	addPoint(0, {0.5, 0.2});
	EXPECT_FALSE(editor.canRedo());
}

TEST_F(CurveSetEditorTest, OnlyAChangeFromElsewhereEmptiesTheHistory)
{
	// The effect hands back what it was given, on every step of a drag as well.
	const auto echo = [this](const CurveSet& set) { editor.setCurves(set); };
	editor.onEdit = echo;
	editor.onCommit = echo;
	editor.mouseDown(at(1, {0.25, 0.75}));
	editor.mouseDragged(at(1, {0.3, 0.6}));
	editor.mouseUp(at(1, {0.3, 0.6}));
	EXPECT_TRUE(editor.undo());
	EXPECT_TRUE(editor.curves().empty());
	EXPECT_TRUE(editor.redo());
	editor.setCurves({});
	EXPECT_FALSE(editor.canUndo());
	EXPECT_FALSE(editor.canRedo());
}

TEST_F(CurveSetEditorTest, TheHistoryIsLimited)
{
	for (std::size_t i = 0; i <= CurveSetEditor::kUndoDepth; ++i) {
		editor.editor(1).setCurve(CurveData(std::vector<Point2D>{{0, 0.001 * static_cast<double>(i + 1)}, {1, 1}}, CurveRole::Remap, CurveDomain::Linear));
		addPoint(1, {1, 1});
	}
	std::size_t steps = 0;
	while (editor.undo()) {
		++steps;
	}
	EXPECT_EQ(steps, CurveSetEditor::kUndoDepth);
	EXPECT_FALSE(editor.curves().empty());
}

TEST_F(CurveSetEditorTest, TheUndoKeysFollowThePlatform)
{
	using enum OverlayModifier;
	editor.macConvention = true;
	// Taken with nothing to undo, so the host undoes nothing of its own.
	EXPECT_TRUE(press('z', {Command}));
	EXPECT_TRUE(commits.empty());
	addPoint(1, {0.25, 0.75});
	EXPECT_FALSE(press('z', {}));
	EXPECT_FALSE(press('z', {Control}));
	EXPECT_FALSE(press('z', {Command, Alt}));
	EXPECT_FALSE(press('y', {Command}));
	EXPECT_FALSE(press('s', {Command}));
	EXPECT_EQ(editor.curves().size(), 1u);
	EXPECT_TRUE(press('z', {Command}));
	EXPECT_TRUE(editor.curves().empty());
	EXPECT_TRUE(press('Z', {Command, Shift}));
	EXPECT_EQ(editor.curves().size(), 1u);

	editor.macConvention = false;
	EXPECT_FALSE(press('z', {Command}));
	EXPECT_TRUE(press('z', {Control}));
	EXPECT_TRUE(editor.curves().empty());
	EXPECT_TRUE(press('y', {Control}));
	EXPECT_EQ(editor.curves().size(), 1u);
	press('Z', {Control});
	EXPECT_TRUE(press('z', {Control, Shift}));
	EXPECT_EQ(editor.curves().size(), 1u);
}

TEST_F(CurveSetEditorTest, TheMenuUndoesAndRedoes)
{
	const Point2D between{10, editor.stripBounds(0).y2 + 5};
	std::vector<ViewMenuItem> rows = editor.menu(between);
	ASSERT_EQ(rows.size(), 2u);
	EXPECT_EQ(rows[0].title, "Undo");
	EXPECT_EQ(rows[1].title, "Redo");
	EXPECT_FALSE(rows[0].enabled);
	EXPECT_FALSE(rows[1].enabled);
	addPoint(1, {0.25, 0.75});
	rows = editor.menu(between);
	EXPECT_TRUE(rows[0].enabled);
	rows[0].action();
	EXPECT_TRUE(editor.curves().empty());
	rows = editor.menu(between);
	EXPECT_TRUE(rows[1].enabled);
	rows[1].action();
	EXPECT_EQ(editor.curves().size(), 1u);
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
