// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The path part over both backings: hit preference, vertex and tangent drags with their
// modifiers, inserting, deleting, the corner toggle, the body drag, and the drawing.
#include <ofxgrip/core/OverlayPath.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <map>

using namespace ofxgrip;

namespace {

class Store final : public OverlayParameters {
public:
	bool getPoint(ParameterId id, Time, Point2D& out) override
	{
		auto it = points.find(id);
		if (it == points.end()) {
			return false;
		}
		out = it->second;
		return true;
	}
	bool setPoint(ParameterId id, Time, const Point2D& value) override
	{
		if (points.count(id) == 0) {
			return false;
		}
		points[id] = value;
		return true;
	}
	bool getNumber(ParameterId id, Time, double& out) override
	{
		auto it = numbers.find(id);
		if (it == numbers.end()) {
			return false;
		}
		out = it->second;
		return true;
	}
	bool setNumber(ParameterId id, Time, double value) override
	{
		numbers[id] = value;
		return true;
	}
	bool getPath(ParameterId id, Time, PathData& out) override
	{
		auto it = paths.find(id);
		if (it == paths.end()) {
			return false;
		}
		out = it->second;
		return true;
	}
	bool setPath(ParameterId id, Time, const PathData& value) override
	{
		if (paths.count(id) == 0) {
			return false;
		}
		paths[id] = value;
		++pathWrites;
		return true;
	}
	std::map<ParameterId, Point2D> points;
	std::map<ParameterId, double> numbers;
	std::map<ParameterId, PathData> paths;
	int pathWrites{0};
};

enum : ParameterId { kPath = 1, kA = 2, kB = 3, kC = 4, kIn = 5, kOut = 6, kWeight = 7 };

OverlayGeometry geometry()
{
	OverlayGeometry g;
	g.imageBounds = {0, 0, 100, 100};
	return g;
}

PathVertex linear(double x, double y)
{
	PathVertex v;
	v.location = {x, y};
	return v;
}

PathVertex smooth(double x, double y, Point2D in, Point2D out)
{
	PathVertex v = linear(x, y);
	v.inTangent = in;
	v.outTangent = out;
	v.style = PathStyle::Bezier;
	return v;
}

/*! A, then B with tangents 20 long, then C, all on y = 10. */
PathData threeVertices()
{
	const PathVertex v[] = {linear(10, 10), smooth(50, 10, {-20, 0}, {20, 0}), linear(90, 10)};
	return PathData(v, false);
}

OverlayModifiers with(OverlayModifier m)
{
	OverlayModifiers out;
	out.set(m);
	return out;
}

const PathVertex& vertexOf(const Store& store, std::size_t index)
{
	return store.paths.at(kPath).vertices().at(index);
}

}  // namespace

TEST(OverlayPath, AHitPrefersAVertexThenATangentThenTheStroke)
{
	Store store;
	store.paths[kPath] = threeVertices();
	OverlayControl control(store);
	auto* part = static_cast<PathPart*>(control.addPart(std::make_unique<PathPart>(1, kPath, kPathPartAll)));
	const OverlayGeometry g = geometry();
	EXPECT_TRUE(part->usesPathParameter());
	EXPECT_EQ(control.hitTest({50, 10}, g), 1);  // vertex B
	EXPECT_EQ(control.hitTest({70, 12}, g), 1);  // B's out tangent tip, over the stroke
	EXPECT_EQ(control.hitTest({20, 13}, g), 1);  // the stroke
	EXPECT_EQ(control.hitTest({20, 30}, g), 0);

	// Without the edit and body options the stroke answers no hit.
	OverlayControl handlesOnly(store);
	handlesOnly.addPart(std::make_unique<PathPart>(1, kPath, PathPartOption::VertexHandles | PathPartOption::TangentHandles));
	EXPECT_EQ(handlesOnly.hitTest({20, 13}, g), 0);
	EXPECT_EQ(handlesOnly.hitTest({70, 12}, g), 1);

	// A path the store lacks answers nothing and draws nothing.
	OverlayControl missing(store);
	missing.addPart(std::make_unique<PathPart>(1, 99, kPathPartAll));
	EXPECT_EQ(missing.hitTest({50, 10}, g), 0);
	RecordingDrawKit kit;
	missing.draw(kit, g);
	EXPECT_EQ(kit.count("strip"), 0u);
}

TEST(OverlayPath, DrawingStartsFromAnEmptyPathAndClosesOnTheFirstCorner)
{
	Store store;
	store.paths[kPath] = PathData();
	OverlayControl plain(store);
	plain.addPart(std::make_unique<PathPart>(1, kPath, kPathPartAll));
	const OverlayGeometry g = geometry();
	EXPECT_EQ(plain.hitTest({10, 10}, g), 0);

	OverlayControl control(store);
	control.addPart(std::make_unique<PathPart>(1, kPath, static_cast<std::uint8_t>(kPathPartAll | static_cast<std::uint8_t>(PathPartOption::Drawing))));
	const auto press = [&](Point2D at) {
		EXPECT_EQ(control.hitTest(at, g), 1);
		control.penDown(at, {}, g);
		control.penUp(at, {}, g);
	};
	press({10, 10});
	press({90, 10});
	// Two corners have no area, so a press on the first one closes nothing.
	press({10, 10});
	EXPECT_FALSE(store.paths[kPath].closed());
	EXPECT_EQ(store.paths[kPath].vertices().size(), 2u);
	// The press that adds a corner also drags it.
	control.penDown({90, 70}, {}, g);
	control.penMotion({90, 80}, {}, g);
	control.penUp({90, 80}, {}, g);
	ASSERT_EQ(store.paths[kPath].vertices().size(), 3u);
	EXPECT_EQ(vertexOf(store, 2).location, (Point2D{90, 80}));
	press({10, 10});
	EXPECT_TRUE(store.paths[kPath].closed());
	EXPECT_EQ(store.paths[kPath].vertices().size(), 3u);
	// A closed path takes no more corners.
	EXPECT_EQ(control.hitTest({30, 90}, g), 0);
}

TEST(OverlayPath, AVertexDragMovesTheVertexAndItsTangents)
{
	Store store;
	store.paths[kPath] = threeVertices();
	OverlayControl control(store);
	auto* part = static_cast<PathPart*>(control.addPart(std::make_unique<PathPart>(1, kPath, kPathPartAll)));
	const OverlayGeometry g = geometry();
	EXPECT_FALSE(control.penDown({50, 10}, {}, g));
	EXPECT_EQ(part->selectedVertex(), 1);
	EXPECT_FALSE(part->handlesConstrainDrag());
	EXPECT_TRUE(control.penMotion({55, 20}, {}, g));
	EXPECT_EQ(vertexOf(store, 1).location, (Point2D{55, 20}));
	EXPECT_EQ(vertexOf(store, 1).inTangent, (Point2D{-20, 0}));
	control.penUp({55, 20}, {}, g);
	EXPECT_EQ(part->selectedVertex(), 1);
}

TEST(OverlayPath, ATangentDragMirrorsSnapsBreaksAndRetracts)
{
	Store store;
	store.paths[kPath] = threeVertices();
	OverlayControl control(store);
	control.macConvention = true;
	auto* part = static_cast<PathPart*>(control.addPart(std::make_unique<PathPart>(1, kPath, kPathPartAll)));
	const OverlayGeometry g = geometry();

	// The opposite tangent turns to stay collinear and keeps its length.
	control.penDown({70, 10}, {}, g);
	EXPECT_TRUE(part->handlesConstrainDrag());
	EXPECT_TRUE(part->handlesFineDrag());
	EXPECT_TRUE(control.penMotion({50, 30}, {}, g));
	EXPECT_EQ(vertexOf(store, 1).outTangent, (Point2D{0, 20}));
	EXPECT_EQ(vertexOf(store, 1).inTangent, (Point2D{0, -20}));

	// Alt breaks the pair: the control applies no fine drag to a tangent.
	EXPECT_TRUE(control.penMotion({60, 10}, with(OverlayModifier::Alt), g));
	EXPECT_EQ(vertexOf(store, 1).outTangent, (Point2D{10, 0}));
	EXPECT_EQ(vertexOf(store, 1).inTangent, (Point2D{0, -20}));

	// Shift snaps the angle to 45° and keeps the length.
	EXPECT_TRUE(control.penMotion({70, 31}, with(OverlayModifier::Shift), g));
	const double side = std::sqrt(20.0 * 20.0 + 21.0 * 21.0) / std::sqrt(2.0);
	EXPECT_NEAR(vertexOf(store, 1).outTangent.x, side, 1e-9);
	EXPECT_NEAR(vertexOf(store, 1).outTangent.y, side, 1e-9);
	EXPECT_NEAR(vertexOf(store, 1).inTangent.x, -std::sqrt(200.0), 1e-9);

	// The delete modifier retracts the dragged tangent onto its vertex.
	EXPECT_TRUE(control.penMotion({80, 40}, with(OverlayModifier::Command), g));
	EXPECT_EQ(vertexOf(store, 1).outTangent, (Point2D{0, 0}));
	control.penUp({80, 40}, {}, g);
}

TEST(OverlayPath, AnEditablePathInsertsAndDeletesVertices)
{
	Store store;
	const PathVertex v[] = {linear(10, 10), linear(90, 10)};
	store.paths[kPath] = PathData(v, false);
	OverlayControl control(store);
	control.macConvention = true;
	// Every press lands well apart in time, so no pair is a double click.
	double now = 0.0;
	control.clock = [&now] { return now += 10.0; };
	auto* part = static_cast<PathPart*>(control.addPart(std::make_unique<PathPart>(1, kPath, PathPartOption::VertexHandles | PathPartOption::Editable)));
	const OverlayGeometry g = geometry();

	// A segment press inserts a vertex on the curve and the drag places it.
	EXPECT_TRUE(control.penDown({40, 12}, {}, g));
	ASSERT_EQ(store.paths[kPath].vertices().size(), 3u);
	EXPECT_EQ(vertexOf(store, 1).location, (Point2D{40, 10}));
	EXPECT_EQ(vertexOf(store, 1).style, PathStyle::Linear);
	EXPECT_EQ(part->selectedVertex(), 1);
	EXPECT_TRUE(control.penMotion({40, 30}, {}, g));
	EXPECT_EQ(vertexOf(store, 1).location, (Point2D{40, 30}));
	control.penUp({40, 30}, {}, g);

	// A delete click removes the vertex; the minimum count holds the last two.
	EXPECT_TRUE(control.penDown({40, 30}, with(OverlayModifier::Command), g));
	control.penUp({40, 30}, {}, g);
	EXPECT_EQ(store.paths[kPath].vertices().size(), 2u);
	EXPECT_EQ(part->selectedVertex(), -1);
	EXPECT_FALSE(control.penDown({10, 10}, with(OverlayModifier::Command), g));
	control.penUp({10, 10}, {}, g);
	EXPECT_EQ(store.paths[kPath].vertices().size(), 2u);

	// Delete and Backspace remove the selected vertex; other keys do nothing.
	control.penDown({60, 11}, {}, g);
	control.penUp({60, 11}, {}, g);
	ASSERT_EQ(store.paths[kPath].vertices().size(), 3u);
	EXPECT_FALSE(control.keyDown('a', {}, g));
	EXPECT_TRUE(control.keyDown(kOverlayKeyDelete, {}, g));
	EXPECT_EQ(store.paths[kPath].vertices().size(), 2u);
	EXPECT_FALSE(control.keyDown(kOverlayKeyBackSpace, {}, g));  // nothing selected

	// The Windows and Linux convention deletes with Control.
	control.macConvention = false;
	control.penDown({60, 11}, {}, g);
	control.penUp({60, 11}, {}, g);
	EXPECT_FALSE(control.penDown({60, 10}, with(OverlayModifier::Command), g));
	control.penUp({60, 10}, {}, g);
	EXPECT_EQ(store.paths[kPath].vertices().size(), 3u);
	EXPECT_TRUE(control.penDown({60, 10}, with(OverlayModifier::Control), g));
	control.penUp({60, 10}, {}, g);
	EXPECT_EQ(store.paths[kPath].vertices().size(), 2u);
}

TEST(OverlayPath, ADoubleClickTogglesCornerAndSmooth)
{
	Store store;
	const PathVertex v[] = {linear(10, 10), linear(50, 10), linear(90, 10)};
	store.paths[kPath] = PathData(v, false);
	OverlayControl control(store);
	double now = 0.0;
	control.clock = [&now] { return now; };
	control.addPart(std::make_unique<PathPart>(1, kPath, PathPartOption::VertexHandles | PathPartOption::Editable));
	const OverlayGeometry g = geometry();
	auto click = [&](double at) {
		now = at;
		const bool changed = control.penDown({50, 10}, {}, g);
		control.penUp({50, 10}, {}, g);
		return changed;
	};

	EXPECT_FALSE(click(0.0));
	EXPECT_TRUE(click(0.2));
	EXPECT_EQ(vertexOf(store, 1).style, PathStyle::Bezier);
	EXPECT_NEAR(vertexOf(store, 1).outTangent.x, 80.0 / 6.0, 1e-9);
	EXPECT_NEAR(vertexOf(store, 1).inTangent.x, -80.0 / 6.0, 1e-9);
	// A third press starts a new pair, and presses too far apart in time are two clicks.
	EXPECT_FALSE(click(0.3));
	EXPECT_FALSE(click(1.0));
	EXPECT_TRUE(click(1.1));
	EXPECT_EQ(vertexOf(store, 1).style, PathStyle::Linear);
	EXPECT_EQ(vertexOf(store, 1).outTangent, (Point2D{0, 0}));
}

TEST(OverlayPath, ABodyDragMovesTheWholePath)
{
	Store store;
	store.paths[kPath] = threeVertices();
	OverlayControl control(store);
	control.addPart(std::make_unique<PathPart>(1, kPath, static_cast<std::uint8_t>(PathPartOption::BodyDrag)));
	const OverlayGeometry g = geometry();
	EXPECT_FALSE(control.penDown({30, 12}, {}, g));
	EXPECT_TRUE(control.penMotion({35, 17}, {}, g));
	EXPECT_EQ(vertexOf(store, 0).location, (Point2D{15, 15}));
	EXPECT_EQ(vertexOf(store, 2).location, (Point2D{95, 15}));
	EXPECT_EQ(vertexOf(store, 1).outTangent, (Point2D{20, 0}));
	control.penUp({35, 17}, {}, g);

	// An editable path without the body option inserts on a segment and does not translate.
	OverlayControl editable(store);
	editable.addPart(std::make_unique<PathPart>(1, kPath, static_cast<std::uint8_t>(PathPartOption::Editable)));
	EXPECT_TRUE(editable.penDown({30, 16}, {}, g));
	EXPECT_EQ(store.paths[kPath].vertices().size(), 4u);
}

TEST(OverlayPath, ThePointBackingReadsAndWritesItsParameters)
{
	Store store;
	store.points = {{kA, {10, 10}}, {kB, {50, 10}}, {kC, {90, 10}}, {kIn, {-20, 0}}, {kOut, {20, 0}}};
	store.numbers[kWeight] = 0.5;
	OverlayControl control(store);
	double now = 0.0;
	control.clock = [&now] { return now; };
	auto owned = std::make_unique<PathPart>(1, std::vector<ParameterId>{kA, kB, kC}, false, kPathPartAll);
	owned->inTangents = {kParameterIdNone, kIn};
	owned->outTangents = {kParameterIdNone, kOut};
	owned->splineWeights = {kWeight};
	auto* part = static_cast<PathPart*>(control.addPart(std::move(owned)));
	const OverlayGeometry g = geometry();

	PathData read;
	ASSERT_TRUE(part->read(0, read));
	ASSERT_EQ(read.vertices().size(), 3u);
	EXPECT_FALSE(part->usesPathParameter());
	EXPECT_EQ(read.vertices()[0].style, PathStyle::Linear);
	EXPECT_EQ(read.vertices()[0].splineWeight, 0.5);
	EXPECT_EQ(read.vertices()[1].style, PathStyle::Bezier);
	EXPECT_EQ(read.vertices()[1].outTangent, (Point2D{20, 0}));

	// A vertex drag writes its location parameter; a tangent drag writes both tangents.
	control.penDown({90, 10}, {}, g);
	control.penMotion({90, 20}, {}, g);
	control.penUp({90, 20}, {}, g);
	EXPECT_EQ(store.points[kC], (Point2D{90, 20}));
	now = 5.0;
	control.penDown({70, 10}, {}, g);
	control.penMotion({50, 30}, {}, g);
	control.penUp({50, 30}, {}, g);
	EXPECT_EQ(store.points[kOut], (Point2D{0, 20}));
	EXPECT_EQ(store.points[kIn], (Point2D{0, -20}));

	// Inserting and deleting need the path backing.
	now = 10.0;
	EXPECT_FALSE(control.penDown({30, 12}, {}, g));
	control.penUp({30, 12}, {}, g);
	EXPECT_EQ(store.points.size(), 5u);

	// The corner toggle writes the tangents and the style; a vertex without tangent
	// parameters keeps its style.
	now = 20.0;
	control.penDown({50, 10}, {}, g);
	control.penUp({50, 10}, {}, g);
	now = 20.1;
	EXPECT_TRUE(control.penDown({50, 10}, {}, g));
	control.penUp({50, 10}, {}, g);
	ASSERT_GE(part->styles.size(), 2u);
	EXPECT_EQ(part->styles[1], PathStyle::Linear);
	EXPECT_EQ(store.points[kOut], (Point2D{0, 0}));
	now = 30.0;
	control.penDown({10, 10}, {}, g);
	control.penUp({10, 10}, {}, g);
	now = 30.1;
	EXPECT_FALSE(control.penDown({10, 10}, {}, g));
	control.penUp({10, 10}, {}, g);
	ASSERT_TRUE(part->read(0, read));
	EXPECT_EQ(read.vertices()[0].style, PathStyle::Linear);

	// The body drag moves every location parameter.
	OverlayControl body(store);
	body.addPart(std::make_unique<PathPart>(1, std::vector<ParameterId>{kA, kB, kC}, true, static_cast<std::uint8_t>(PathPartOption::BodyDrag)));
	body.penDown({30, 11}, {}, g);
	EXPECT_TRUE(body.penMotion({31, 12}, {}, g));
	EXPECT_EQ(store.points[kA], (Point2D{11, 11}));
	EXPECT_EQ(store.points[kC], (Point2D{91, 21}));
}

TEST(OverlayPath, ThePathDrawsItsStrokeTangentsAndHandles)
{
	Store store;
	store.paths[kPath] = threeVertices();
	OverlayControl control(store);
	auto owned = std::make_unique<PathPart>(1, kPath, kPathPartAll);
	owned->color = {0.0f, 1.0f, 0.0f, 1.0f};
	control.addPart(std::move(owned));
	const OverlayGeometry g = geometry();
	RecordingDrawKit kit;
	control.draw(kit, g);
	EXPECT_EQ(kit.count("strip"), 1u);
	EXPECT_EQ(kit.count("lines"), 2u);  // B's two tangent stems
	EXPECT_EQ(kit.count("loop"), 5u);   // two tangent handles and three vertex handles
	EXPECT_EQ(kit.count("rect"), 0u);
	for (const DrawRecord& r : kit.records) {
		if (r.op == "strip") {
			EXPECT_EQ(r.color, (OverlayColor{0.0f, 1.0f, 0.0f, 1.0f}));
			EXPECT_EQ(r.points.front(), (Point2D{10, 10}));
			EXPECT_EQ(r.points.back(), (Point2D{90, 10}));
		}
	}
	// The selected vertex draws filled; retracted tangents draw nothing.
	control.penDown({50, 10}, {}, g);
	control.penUp({50, 10}, {}, g);
	store.paths[kPath] = store.paths[kPath].replacing(1, smooth(50, 10, {0, 0}, {0, 0}));
	RecordingDrawKit selected;
	control.draw(selected, g);
	EXPECT_EQ(selected.count("rect"), 1u);
	EXPECT_EQ(selected.count("lines"), 0u);
}
