// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/CurveEditor.hpp>

#include <gtest/gtest.h>

#include <array>
#include <vector>

using namespace ofxgrip;

namespace {

constexpr OverlayModifiers with(OverlayModifier m)
{
	OverlayModifiers modifiers;
	modifiers.set(m);
	return modifiers;
}

/*! A strip whose curve spans 200 by 100 points, with a middle point at (0.5, 0.5). */
class CurveEditorTest : public ::testing::Test {
protected:
	void SetUp() override { prepare(editor); }

	void prepare(CurveEditor& e)
	{
		e.macConvention = true;
		e.setSize({208, 108});
		e.onEdit = [this](const CurveData& c) { edits.push_back(c); };
		e.onCommit = [this](const CurveData& c) { commits.push_back(c); };
	}
	void addMiddlePoint(CurveEditor& e, double y = 0.5)
	{
		const std::array<Point2D, 3> points{Point2D{0, 0}, Point2D{0.5, y}, Point2D{1, 1}};
		e.setCurve(CurveData(points, CurveRole::Remap, CurveDomain::Linear));
	}
	void press(CurveEditor& e, Point2D curvePoint, OverlayModifiers modifiers = {}, int clicks = 1) { e.mouseDown({e.viewPoint(curvePoint), modifiers, clicks}); }
	void dragTo(CurveEditor& e, Point2D curvePoint, OverlayModifiers modifiers = {}) { e.mouseDragged({e.viewPoint(curvePoint), modifiers, 1}); }

	static void expectNear(const Point2D& actual, const Point2D& expected)
	{
		EXPECT_NEAR(actual.x, expected.x, 1e-9);
		EXPECT_NEAR(actual.y, expected.y, 1e-9);
	}

	CurveEditor editor;
	std::vector<CurveData> edits;
	std::vector<CurveData> commits;
};

RecordingDrawKit drawn(CurveEditor& editor)
{
	RecordingDrawKit kit;
	editor.draw(kit);
	return kit;
}

std::vector<std::string> texts(const RecordingDrawKit& kit)
{
	std::vector<std::string> out;
	for (const DrawRecord& record : kit.records) {
		if (record.op == "text") {
			out.push_back(record.text);
		}
	}
	return out;
}

}  // namespace

// ---- Geometry -----------------------------------------------------------------------------------

TEST_F(CurveEditorTest, TheCurveSpansAnInsetOfTheView)
{
	expectNear(editor.viewPoint({0, 0}), {4, 4});
	expectNear(editor.viewPoint({1, 1}), {204, 104});
	expectNear(editor.curvePoint(editor.viewPoint({0.25, 0.75})), {0.25, 0.75});
}

TEST_F(CurveEditorTest, ALinearPositionOutsideTheStripClampsAndACircularXFolds)
{
	expectNear(editor.curvePoint({-50, 500}), {0, 1});
	CurveEditor hue(CurveRole::Shift, CurveDomain::Circular);
	prepare(hue);
	expectNear(hue.curvePoint({254, 54}), {0.25, 0.5});
}

TEST_F(CurveEditorTest, AnUnsizedViewMapsWithoutDividingByZero)
{
	CurveEditor empty;
	expectNear(empty.curvePoint({10, 10}), {0, 0});
	EXPECT_GT(drawn(empty).records.size(), 0u);
}

// ---- The curve ----------------------------------------------------------------------------------

TEST_F(CurveEditorTest, ItStartsWithTheNeutralCurveOfItsRole)
{
	EXPECT_EQ(editor.curve(), CurveData::identity(CurveRole::Remap, CurveDomain::Linear));
	EXPECT_EQ(CurveEditor(CurveRole::Shift, CurveDomain::Circular).curve(), CurveData::identity(CurveRole::Shift, CurveDomain::Circular));
}

TEST_F(CurveEditorTest, SettingACurveReportsNoEditAndDropsAStaleSelection)
{
	addMiddlePoint(editor);
	press(editor, {0.5, 0.5});
	editor.mouseUp({editor.viewPoint({0.5, 0.5}), {}, 1});
	ASSERT_EQ(editor.selectedPoint(), 1u);
	commits.clear();
	editor.setCurve(CurveData::identity(CurveRole::Remap, CurveDomain::Linear));
	EXPECT_FALSE(editor.selectedPoint());
	EXPECT_TRUE(edits.empty());
	EXPECT_TRUE(commits.empty());
}

TEST_F(CurveEditorTest, TheSelectionFollowsItsPointIntoAnotherCurve)
{
	addMiddlePoint(editor);
	press(editor, {0.5, 0.5});
	editor.mouseUp({editor.viewPoint({0.5, 0.5}), {}, 1});
	ASSERT_EQ(editor.selectedPoint(), 1u);
	const std::array<Point2D, 4> more{Point2D{0, 0}, Point2D{0.25, 0.9}, Point2D{0.5, 0.5}, Point2D{1, 1}};
	editor.setCurve(CurveData(more, CurveRole::Remap, CurveDomain::Linear));
	EXPECT_EQ(editor.selectedPoint(), 2u);
	// Another point takes the index, and the selection does not move to it.
	const std::array<Point2D, 4> without{Point2D{0, 0}, Point2D{0.25, 0.9}, Point2D{0.75, 0.5}, Point2D{1, 1}};
	editor.setCurve(CurveData(without, CurveRole::Remap, CurveDomain::Linear));
	EXPECT_FALSE(editor.selectedPoint());
}

TEST_F(CurveEditorTest, AHandlerCanAdjustTheCurveDuringADrag)
{
	addMiddlePoint(editor);
	press(editor, {0.5, 0.5});
	editor.onEdit = [this](const CurveData&) { addMiddlePoint(editor, 0.6); };
	dragTo(editor, {0.5, 0.9});
	EXPECT_EQ(editor.selectedPoint(), 1u);
}

TEST_F(CurveEditorTest, ACurveOfAnotherRoleTakesTheEditors)
{
	editor.setCurve(CurveData::identity(CurveRole::Shift, CurveDomain::Circular));
	EXPECT_EQ(editor.curve().role(), CurveRole::Remap);
	EXPECT_EQ(editor.curve().domain(), CurveDomain::Linear);
}

// ---- Points -------------------------------------------------------------------------------------

TEST_F(CurveEditorTest, AClickAwayFromEveryPointAddsOneAndTheReleaseCommits)
{
	press(editor, {0.25, 0.75});
	ASSERT_EQ(editor.curve().points().size(), 3u);
	expectNear(editor.curve().points()[1], {0.25, 0.75});
	EXPECT_EQ(editor.selectedPoint(), 1u);
	EXPECT_EQ(edits.size(), 1u);
	EXPECT_TRUE(commits.empty());
	editor.mouseUp({});
	ASSERT_EQ(commits.size(), 1u);
	EXPECT_EQ(commits[0], editor.curve());
}

TEST_F(CurveEditorTest, AClickOnAPointSelectsItWithoutEditing)
{
	addMiddlePoint(editor);
	const Point2D at = editor.viewPoint({0.5, 0.5});
	editor.mouseDown({{at.x + 5, at.y}, {}, 1});
	EXPECT_EQ(editor.selectedPoint(), 1u);
	EXPECT_EQ(editor.curve().points().size(), 3u);
	editor.mouseUp({});
	EXPECT_TRUE(edits.empty());
	EXPECT_TRUE(commits.empty());
}

TEST_F(CurveEditorTest, ADragBackToTheStartCommitsNothing)
{
	addMiddlePoint(editor);
	const CurveData before = editor.curve();
	press(editor, {0.5, 0.5});
	dragTo(editor, {0.6, 0.7});
	dragTo(editor, {0.5, 0.5});
	editor.mouseUp({});
	EXPECT_EQ(editor.curve(), before);
	EXPECT_EQ(edits.size(), 2u);
	EXPECT_TRUE(commits.empty());
}

TEST_F(CurveEditorTest, AClickJustOutsideTheHitRadiusAddsAPoint)
{
	addMiddlePoint(editor);
	const Point2D at = editor.viewPoint({0.5, 0.5});
	editor.mouseDown({{at.x + 7, at.y}, {}, 1});
	EXPECT_EQ(editor.curve().points().size(), 4u);
}

TEST_F(CurveEditorTest, ADragMovesThePointAndCommitsOnce)
{
	addMiddlePoint(editor);
	press(editor, {0.5, 0.5});
	dragTo(editor, {0.6, 0.7});
	dragTo(editor, {0.4, 0.8});
	expectNear(editor.curve().points()[1], {0.4, 0.8});
	EXPECT_EQ(edits.size(), 2u);
	editor.mouseUp({});
	editor.mouseUp({});
	EXPECT_EQ(commits.size(), 1u);
}

TEST_F(CurveEditorTest, APointDraggedPastAnotherStaysSelected)
{
	addMiddlePoint(editor);
	press(editor, {0.25, 0.2});
	ASSERT_EQ(editor.selectedPoint(), 1u);
	dragTo(editor, {0.75, 0.2});
	EXPECT_EQ(editor.selectedPoint(), 2u);
	expectNear(editor.curve().points()[2], {0.75, 0.2});
}

TEST_F(CurveEditorTest, ALinearEndpointKeepsItsX)
{
	press(editor, {0, 0});
	dragTo(editor, {0.4, 0.3});
	expectNear(editor.curve().points().front(), {0, 0.3});
	editor.mouseUp({});
	press(editor, {1, 1});
	dragTo(editor, {0.6, 0.8});
	expectNear(editor.curve().points().back(), {1, 0.8});
}

TEST_F(CurveEditorTest, ACircularPointWrapsAroundTheEdge)
{
	CurveEditor hue(CurveRole::Shift, CurveDomain::Circular);
	prepare(hue);
	press(hue, {0.9, 0.7});
	dragTo(hue, {1.1, 0.7});
	ASSERT_TRUE(hue.selectedPoint());
	expectNear(hue.curve().points()[*hue.selectedPoint()], {0.1, 0.7});
}

TEST_F(CurveEditorTest, ADragWithoutAPressChangesNothing)
{
	dragTo(editor, {0.5, 0.9});
	editor.mouseUp({});
	EXPECT_TRUE(edits.empty());
	EXPECT_TRUE(commits.empty());
}

// ---- Removal ------------------------------------------------------------------------------------

TEST_F(CurveEditorTest, ADragFarOutsideTheStripRemovesThePoint)
{
	addMiddlePoint(editor);
	press(editor, {0.5, 0.5});
	editor.mouseDragged({{104, 147}, {}, 1});
	EXPECT_EQ(editor.curve().points().size(), 3u);
	editor.mouseDragged({{104, 149}, {}, 1});
	EXPECT_EQ(editor.curve().points().size(), 2u);
	EXPECT_FALSE(editor.selectedPoint());
	dragTo(editor, {0.5, 0.5});
	EXPECT_EQ(editor.curve().points().size(), 2u);
	editor.mouseUp({});
	EXPECT_EQ(commits.size(), 1u);
}

TEST_F(CurveEditorTest, ALinearEndpointIsNeverRemoved)
{
	addMiddlePoint(editor);
	press(editor, {0, 0});
	editor.mouseDragged({{-400, -400}, {}, 1});
	EXPECT_EQ(editor.curve().points().size(), 3u);
	EXPECT_FALSE(editor.keyDown(kOverlayKeyDelete, {}));
	press(editor, {1, 1}, with(OverlayModifier::Command));
	EXPECT_EQ(editor.curve().points().size(), 3u);
}

TEST_F(CurveEditorTest, TheDeleteKeyRemovesTheSelectedPoint)
{
	addMiddlePoint(editor);
	EXPECT_FALSE(editor.keyDown(kOverlayKeyDelete, {}));
	press(editor, {0.5, 0.5});
	editor.mouseUp({});
	commits.clear();
	EXPECT_FALSE(editor.keyDown('x', {}));
	EXPECT_TRUE(editor.keyDown(kOverlayKeyBackSpace, {}));
	EXPECT_EQ(editor.curve().points().size(), 2u);
	EXPECT_EQ(commits.size(), 1u);
}

TEST_F(CurveEditorTest, ACircularCurveKeepsItsLastPoint)
{
	CurveEditor hue(CurveRole::Shift, CurveDomain::Circular);
	prepare(hue);
	const std::array<Point2D, 1> one{Point2D{0.5, 0.5}};
	hue.setCurve(CurveData(one, CurveRole::Shift, CurveDomain::Circular));
	press(hue, {0.5, 0.5}, with(OverlayModifier::Command));
	EXPECT_EQ(hue.curve().points().size(), 1u);
}

TEST_F(CurveEditorTest, TheDeleteModifierRemovesAPointAndAddsNone)
{
	addMiddlePoint(editor);
	press(editor, {0.25, 0.9}, with(OverlayModifier::Command));
	EXPECT_EQ(editor.curve().points().size(), 3u);
	press(editor, {0.5, 0.5}, with(OverlayModifier::Command));
	EXPECT_EQ(editor.curve().points().size(), 2u);
	EXPECT_EQ(commits.size(), 1u);
}

TEST_F(CurveEditorTest, OffTheMacControlDeletes)
{
	editor.macConvention = false;
	addMiddlePoint(editor);
	press(editor, {0.5, 0.5}, with(OverlayModifier::Control));
	EXPECT_EQ(editor.curve().points().size(), 2u);
}

TEST_F(CurveEditorTest, AControlClickOnTheMacIsLeftToTheMenu)
{
	addMiddlePoint(editor);
	press(editor, {0.5, 0.5}, with(OverlayModifier::Control));
	EXPECT_FALSE(editor.selectedPoint());
	EXPECT_EQ(editor.curve().points().size(), 3u);
}

// ---- Reset and menu -----------------------------------------------------------------------------

TEST_F(CurveEditorTest, ADoubleClickResetsAndCommitsOnce)
{
	addMiddlePoint(editor, 0.9);
	press(editor, {0.5, 0.9});
	editor.mouseUp({});
	commits.clear();
	press(editor, {0.5, 0.9}, {}, 2);
	editor.mouseUp({});
	EXPECT_TRUE(editor.curve().isIdentity());
	EXPECT_EQ(commits.size(), 1u);
}

TEST_F(CurveEditorTest, TheMenuOffersDeletionOnlyOverAPoint)
{
	addMiddlePoint(editor);
	std::vector<ViewMenuItem> away = editor.menu(editor.viewPoint({0.25, 0.9}));
	ASSERT_EQ(away.size(), 1u);
	EXPECT_EQ(away[0].title, "Reset Curve");
	EXPECT_FALSE(editor.menu(editor.viewPoint({0, 0}))[0].enabled);
	std::vector<ViewMenuItem> over = editor.menu(editor.viewPoint({0.5, 0.5}));
	ASSERT_EQ(over.size(), 3u);
	EXPECT_TRUE(over[0].enabled);
	EXPECT_TRUE(over[1].title.empty());
	over[0].action();
	EXPECT_EQ(editor.curve().points().size(), 2u);
	EXPECT_EQ(commits.size(), 1u);
	// The point is gone, so a second run finds nothing.
	over[0].action();
	EXPECT_EQ(commits.size(), 1u);
	over[2].action();
	EXPECT_EQ(commits.size(), 2u);
}

// ---- Drag modifiers -----------------------------------------------------------------------------

TEST_F(CurveEditorTest, AnAltDragMovesATenthAndNeverJumps)
{
	addMiddlePoint(editor);
	press(editor, {0.5, 0.5});
	dragTo(editor, {0.7, 0.5}, with(OverlayModifier::Alt));
	expectNear(editor.curve().points()[1], {0.52, 0.5});
	dragTo(editor, {0.8, 0.5});
	expectNear(editor.curve().points()[1], {0.62, 0.5});
}

TEST_F(CurveEditorTest, ASlowedDragFarOutsideMovesThePoint)
{
	addMiddlePoint(editor);
	press(editor, {0.5, 0.5});
	editor.mouseDragged({{104, 254}, with(OverlayModifier::Alt), 1});
	ASSERT_EQ(editor.curve().points().size(), 3u);
	expectNear(editor.curve().points()[1], {0.5, 0.7});
}

TEST_F(CurveEditorTest, TheSlowDragScaleStaysInItsRange)
{
	EXPECT_EQ(editor.slowDragScale(), 0.1);
	editor.setSlowDragScale(0);
	EXPECT_EQ(editor.slowDragScale(), 0.01);
	editor.setSlowDragScale(7);
	EXPECT_EQ(editor.slowDragScale(), 1.0);
}

TEST_F(CurveEditorTest, AShiftDragHoldsTheAxisThatMovedLess)
{
	addMiddlePoint(editor);
	press(editor, {0.5, 0.5});
	dragTo(editor, {0.8, 0.6}, with(OverlayModifier::Shift));
	expectNear(editor.curve().points()[1], {0.8, 0.5});
	dragTo(editor, {0.6, 0.9}, with(OverlayModifier::Shift));
	expectNear(editor.curve().points()[1], {0.5, 0.9});
}

// ---- Redraw and readout -------------------------------------------------------------------------

TEST_F(CurveEditorTest, EveryChangeAsksForARedraw)
{
	int redraws = 0;
	editor.invalidate = [&] { ++redraws; };
	editor.setSize({208, 108});
	EXPECT_EQ(redraws, 0);
	addMiddlePoint(editor);
	EXPECT_EQ(redraws, 1);
	press(editor, {0.5, 0.5});
	EXPECT_EQ(redraws, 2);
	dragTo(editor, {0.6, 0.6});
	EXPECT_EQ(redraws, 3);
	editor.setSize({300, 108});
	EXPECT_EQ(redraws, 4);
}

TEST_F(CurveEditorTest, TheTriggerDecidesWhetherAHoverCounts)
{
	addMiddlePoint(editor);
	CurveEditorStyle style;
	const Point2D over = editor.viewPoint({0.5, 0.5});
	editor.mouseMoved({over, {}, 1});
	EXPECT_FALSE(editor.readoutPoint());
	style.readoutTrigger = CurveReadoutTrigger::ActiveAndHover;
	editor.setStyle(style);
	editor.mouseMoved({over, {}, 1});
	EXPECT_EQ(editor.readoutPoint(), 1u);
	editor.mouseExited();
	EXPECT_FALSE(editor.readoutPoint());
	editor.mouseMoved({over, {}, 1});
	style.readoutTrigger = CurveReadoutTrigger::ActiveAndModifierHover;
	editor.setStyle(style);
	EXPECT_FALSE(editor.readoutPoint());
	editor.mouseMoved({over, with(OverlayModifier::Command), 1});
	EXPECT_EQ(editor.readoutPoint(), 1u);
	editor.mouseMoved({over, {}, 1});
	EXPECT_FALSE(editor.readoutPoint());
	press(editor, {1, 1});
	editor.mouseMoved({over, with(OverlayModifier::Command), 1});
	EXPECT_EQ(editor.readoutPoint(), 2u);
}

TEST_F(CurveEditorTest, EachReadoutUnitFormatsItsValue)
{
	const auto text = [&](CurveReadoutUnits units, CurveDomain domain) {
		CurveEditorStyle style;
		style.readoutUnits = units;
		return CurveEditor(CurveRole::Shift, domain, style).readoutText({0.5, 0.25});
	};
	EXPECT_EQ(text(CurveReadoutUnits::Normalized, CurveDomain::Linear), "0.50, 0.25");
	EXPECT_EQ(text(CurveReadoutUnits::EightBit, CurveDomain::Linear), "128, 64");
	EXPECT_EQ(text(CurveReadoutUnits::Percent, CurveDomain::Linear), "50%, 25%");
	EXPECT_EQ(text(CurveReadoutUnits::DomainAware, CurveDomain::Linear), "128, 64");
	EXPECT_EQ(text(CurveReadoutUnits::DomainAware, CurveDomain::Circular), "180\xC2\xB0, 64");
}

TEST_F(CurveEditorTest, EachReadoutStyleDrawsForTheSelectedPoint)
{
	addMiddlePoint(editor);
	CurveEditorStyle style;
	const auto shown = [&](CurveReadout readout) {
		style.readout = readout;
		editor.setStyle(style);
		return texts(drawn(editor));
	};
	EXPECT_TRUE(shown(CurveReadout::FloatingChip).empty());
	press(editor, {0.5, 0.5});
	EXPECT_TRUE(shown(CurveReadout::None).empty());
	EXPECT_EQ(shown(CurveReadout::FloatingChip), std::vector<std::string>{"0.50, 0.50"});
	EXPECT_EQ(shown(CurveReadout::Corner), std::vector<std::string>{"0.50, 0.50"});
	EXPECT_EQ(shown(CurveReadout::Axis), (std::vector<std::string>{"0.50", "0.50"}));
	EXPECT_TRUE(editor.toolTip().empty());
	EXPECT_TRUE(shown(CurveReadout::SystemTooltip).empty());
	EXPECT_EQ(editor.toolTip(), "0.50, 0.50");
}

TEST_F(CurveEditorTest, TheReadoutStaysInsideTheStrip)
{
	CurveEditorStyle style;
	style.readout = CurveReadout::FloatingChip;
	editor.setStyle(style);
	const RectD bounds = editor.curveBounds();
	for (const Point2D corner : {Point2D{0, 0}, Point2D{1, 1}}) {
		press(editor, corner);
		editor.mouseUp({});
		for (const DrawRecord& record : drawn(editor).records) {
			if (record.op == "text") {
				EXPECT_GE(record.points[0].x, bounds.x1);
				EXPECT_GE(record.points[0].y, bounds.y1);
				EXPECT_LE(record.points[0].x + 60, bounds.x2);
				EXPECT_LE(record.points[0].y + 12, bounds.y2);
			}
		}
	}
}

// ---- Drawing ------------------------------------------------------------------------------------

TEST_F(CurveEditorTest, TheDrawnLineIsTheCurve)
{
	addMiddlePoint(editor, 0.8);
	const RecordingDrawKit kit = drawn(editor);
	ASSERT_EQ(kit.count("strip"), 1u);
	for (const DrawRecord& record : kit.records) {
		if (record.op != "strip") {
			continue;
		}
		ASSERT_EQ(record.points.size(), 200u);
		for (const Point2D& at : record.points) {
			const Point2D value = editor.curvePoint(at);
			EXPECT_NEAR(value.y, editor.curve().evaluate(value.x), 1e-5);
		}
	}
	// One disc for each point.
	EXPECT_EQ(kit.count("polygon"), 3u);
}

TEST_F(CurveEditorTest, AHueLineDrawsItsOwnSegments)
{
	CurveEditorStyle style;
	style.hueLine = true;
	editor.setStyle(style);
	const RecordingDrawKit kit = drawn(editor);
	EXPECT_EQ(kit.count("strip"), 0u);
	EXPECT_EQ(kit.count("lines"), 7u + 199u);
}

TEST_F(CurveEditorTest, TheGridAndTheLineWidthStayUsable)
{
	CurveEditorStyle style;
	style.lineWidth = 90;
	style.gridDivisions = 0;
	editor.setStyle(style);
	EXPECT_EQ(editor.style().lineWidth, 8.0);
	EXPECT_EQ(drawn(editor).count("lines"), 0u);
	style.gridDivisions = 16;
	editor.setStyle(style);
	EXPECT_EQ(drawn(editor).count("lines"), 15u);
}

TEST_F(CurveEditorTest, EachBackgroundDraws)
{
	CurveEditorStyle style;
	editor.setStyle(style);
	EXPECT_EQ(drawn(editor).count("rect"), 1u);
	for (const CurveBackground ramp : {CurveBackground::HueSpectrum, CurveBackground::LumaRamp, CurveBackground::SaturationRamp, CurveBackground::RedRamp, CurveBackground::GreenRamp, CurveBackground::BlueRamp}) {
		style.background = ramp;
		editor.setStyle(style);
		EXPECT_EQ(drawn(editor).count("rect"), 65u);
	}
	style.background = CurveBackground::AlphaChecker;
	editor.setStyle(style);
	EXPECT_GT(drawn(editor).count("rect"), 100u);
}

TEST_F(CurveEditorTest, AVerticalGradientRunsFromTheBottomPaintToTheTop)
{
	CurveEditorStyle style;
	style.background = CurveBackground::HueSpectrum;
	style.bottom = CurvePaint{CurvePaint::Kind::Color, {1, 0, 0, 1}};
	style.top = CurvePaint{CurvePaint::Kind::Color, {0, 0, 1, 1}};
	editor.setStyle(style);
	std::vector<DrawRecord> rows;
	for (const DrawRecord& record : drawn(editor).records) {
		if (record.op == "rect") {
			rows.push_back(record);
		}
	}
	ASSERT_EQ(rows.size(), 33u);
	EXPECT_EQ(rows[1].color, (OverlayColor{1, 0, 0, 0.9f}));
	EXPECT_EQ(rows[32].color, (OverlayColor{0, 0, 1, 0.9f}));
	style.bottom.reset();
	editor.setStyle(style);
	EXPECT_EQ(drawn(editor).count("rect"), 2u);
	style.center = CurvePaint{CurvePaint::Kind::Hue, {}};
	editor.setStyle(style);
	EXPECT_EQ(drawn(editor).count("rect"), 1u + 64u * 32u);
}
