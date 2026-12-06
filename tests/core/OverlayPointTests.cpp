// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The point options read from a parameter's meta map, the constraint math, and the point parts:
// the pinned handle with its mouse speed, the dividers, the name label, and the composite.
#include <ofxgrip/core/OverlayPoint.hpp>

#include <gtest/gtest.h>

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
		points[id] = value;
		return true;
	}
	bool getNumber(ParameterId, Time, double&) override { return false; }
	bool setNumber(ParameterId, Time, double) override { return false; }
	std::map<ParameterId, Point2D> points;
};

constexpr ParameterId kPoint = 1;

OverlayGeometry geometry()
{
	OverlayGeometry g;
	g.imageBounds = {0, 0, 100, 100};
	return g;
}

OverlayModifiers shift()
{
	OverlayModifiers m;
	m.set(OverlayModifier::Shift);
	return m;
}

PointOptions optionsWith(std::map<std::string, Value> meta)
{
	return PointOptions::fromMeta(meta);
}

}  // namespace

TEST(OverlayPoint, OptionsReadTheMetaMapWithFxGripsDefaults)
{
	const PointOptions defaults = PointOptions::fromMeta({});
	EXPECT_EQ(defaults.rangeMinX, 0.0);
	EXPECT_EQ(defaults.rangeMaxY, 1.0);
	EXPECT_EQ(defaults.mouseSpeed, 1.0);
	EXPECT_TRUE(defaults.nameOnlyWhenAbove);
	EXPECT_FALSE(defaults.displayName);
	EXPECT_FALSE(defaults.displayAsPin());
	EXPECT_FALSE(defaults.controlColor.has_value());
	EXPECT_EQ(defaults.distanceFromX, 0.5);
	EXPECT_EQ(defaults.maxDistance, 1.0);
	EXPECT_EQ(defaults.backgroundImageSize, 1.0);
	EXPECT_EQ(defaults.constraint, PointConstraint::AnyDirection);
	EXPECT_EQ(defaults.coordinateMapping, PointCoordinateMapping::Pixel);

	const PointOptions o = optionsWith({
		{"pinDistance", 20.0},
		{"pinAngle", 90},
		{"mouseSpeed", -1.0},
		{"controlColor", RGB{1, 0, 0}},
		{"constraint", 3},
		{"divider", 7},
		{"displayName", true},
		{"nameOnlyWhenAbove", false},
		{"rangeMinX", "left"},
		{"backgroundImage", "dial.png"},
		{"controlSize", -5.0},
		{"coordinateMapping", 1},
		{"distanceShiftOneAxis", 1},
	});
	EXPECT_EQ(o.pinDistance, 20.0);
	EXPECT_EQ(o.pinAngle, 90.0);
	EXPECT_TRUE(o.displayAsPin());
	EXPECT_EQ(o.mouseSpeed, 1.0);
	ASSERT_TRUE(o.controlColor.has_value());
	EXPECT_EQ(*o.controlColor, (OverlayColor{1.0f, 0.0f, 0.0f, 1.0f}));
	EXPECT_EQ(o.constraint, PointConstraint::Distance);
	EXPECT_EQ(o.divider, PointDivider::None);
	EXPECT_TRUE(o.displayName);
	EXPECT_FALSE(o.nameOnlyWhenAbove);
	EXPECT_EQ(o.rangeMinX, 0.0);
	EXPECT_EQ(o.backgroundImage, "dial.png");
	EXPECT_EQ(o.controlSize, 0.0);
	EXPECT_EQ(o.coordinateMapping, PointCoordinateMapping::QuartzComposer);
	EXPECT_TRUE(o.distanceShiftOneAxis);
	EXPECT_EQ(optionsWith({{"controlColor", RGBA{0, 1, 0, 0.5}}}).controlColor, (OverlayColor{0.0f, 1.0f, 0.0f, 0.5f}));
	EXPECT_FALSE(optionsWith({{"controlColor", "red"}}).controlColor.has_value());
}

TEST(OverlayPoint, TheConstraintLocksAxesClampsDistanceAndHoldsTheRange)
{
	const RectD image{0, 0, 100, 200};
	EXPECT_EQ(optionsWith({{"constraint", 1}}).constrain({10, 20}, {30, 50}, false, image), (Point2D{30, 20}));
	EXPECT_EQ(optionsWith({{"constraint", 2}}).constrain({10, 20}, {30, 50}, false, image), (Point2D{10, 50}));

	// The distance location is (50, 100); a maximum of 0.1 is 10 units of the width.
	const PointOptions distance = optionsWith({{"constraint", 3}, {"maxDistance", 0.1}});
	EXPECT_EQ(distance.constrain({}, {80, 100}, false, image), (Point2D{60, 100}));
	EXPECT_EQ(distance.constrain({}, {58, 103}, true, image), (Point2D{58, 103}));
	const PointOptions oneAxis = optionsWith({{"constraint", 3}, {"maxDistance", 0.1}, {"distanceShiftOneAxis", true}});
	EXPECT_EQ(oneAxis.constrain({}, {58, 103}, true, image), (Point2D{58, 100}));
	EXPECT_EQ(oneAxis.constrain({}, {52, 107}, true, image), (Point2D{50, 107}));

	const PointOptions range = optionsWith({{"rangeMaxX", 0.5}, {"rangeMinY", 0.1}});
	EXPECT_EQ(range.constrain({}, {70, 10}, false, image), (Point2D{50, 20}));
	EXPECT_EQ(PointOptions{}.constrain({}, {-5, 250}, false, image), (Point2D{0, 200}));
}

TEST(OverlayPoint, APinnedHandleDragsByTravelTimesTheMouseSpeed)
{
	Store store;
	store.points[kPoint] = {50, 50};
	OverlayControl control(store);
	auto* handle = static_cast<RichPointHandlePart*>(control.addPart(std::make_unique<RichPointHandlePart>(1, kPoint, optionsWith({{"pinDistance", 20.0}, {"pinAngle", 90.0}, {"mouseSpeed", 0.5}}))));
	const OverlayGeometry g = geometry();
	Point2D at;
	ASSERT_TRUE(handle->handlePoint(g, at));
	EXPECT_EQ(at, (Point2D{50, 70}));
	EXPECT_EQ(control.hitTest({50, 70}, g), 1);
	EXPECT_EQ(control.hitTest({50, 50}, g), 0);
	EXPECT_FALSE(handle->handlesConstrainDrag());

	RecordingDrawKit kit;
	control.draw(kit, g);
	ASSERT_EQ(kit.count("lines"), 1u);
	for (const DrawRecord& r : kit.records) {
		if (r.op == "lines") {
			EXPECT_EQ(r.points, (std::vector<Point2D>{{50, 50}, {50, 70}}));
		}
	}

	// The value moves by half the travel and never jumps to the pointer.
	EXPECT_FALSE(control.penDown({51, 71}, {}, g));
	EXPECT_TRUE(control.penMotion({61, 76}, {}, g));
	EXPECT_EQ(store.points[kPoint], (Point2D{55, 52.5}));
	control.penUp({61, 76}, {}, g);
}

TEST(OverlayPoint, AShiftOnlyMouseSpeedClaimsShift)
{
	Store store;
	store.points[kPoint] = {50, 50};
	OverlayControl control(store);
	auto* handle = static_cast<RichPointHandlePart*>(control.addPart(std::make_unique<RichPointHandlePart>(1, kPoint, optionsWith({{"mouseSpeed", 0.5}, {"mouseSpeedShiftOnly", true}}))));
	EXPECT_TRUE(handle->handlesConstrainDrag());
	const OverlayGeometry g = geometry();
	control.penDown({50, 50}, {}, g);
	EXPECT_TRUE(control.penMotion({60, 54}, {}, g));
	EXPECT_EQ(store.points[kPoint], (Point2D{60, 54}));
	// With Shift the speed applies, and the control adds no axis constraint.
	EXPECT_TRUE(control.penMotion({70, 64}, shift(), g));
	EXPECT_EQ(store.points[kPoint], (Point2D{65, 59}));
	control.penUp({70, 64}, {}, g);
}

TEST(OverlayPoint, AColouredHandleFillsAndOutlinesInItsColour)
{
	Store store;
	store.points[kPoint] = {50, 50};
	OverlayControl control(store);
	control.addPart(std::make_unique<RichPointHandlePart>(1, kPoint, optionsWith({{"controlColor", RGB{0, 0, 1}}, {"controlSize", 10.0}})));
	RecordingDrawKit kit;
	control.draw(kit, geometry());
	ASSERT_EQ(kit.count("rect"), 1u);
	for (const DrawRecord& r : kit.records) {
		if (r.op == "rect") {
			EXPECT_EQ(r.points, (std::vector<Point2D>{{45, 45}, {55, 55}}));
			EXPECT_EQ(r.color, (OverlayColor{0.0f, 0.0f, 1.0f, 0.25f}));
		}
		if (r.op == "loop") {
			EXPECT_EQ(r.color, (OverlayColor{0.0f, 0.0f, 1.0f, 1.0f}));
		}
	}
}

TEST(OverlayPoint, AThinDividerDrawsAndAThickOneIsTheControl)
{
	Store store;
	store.points[kPoint] = {50, 50};
	const OverlayGeometry g = geometry();

	OverlayControl thin(store);
	thin.addParts(pointParts(optionsWith({{"constraint", 1}, {"divider", 1}}), 1, kPoint, ""));
	ASSERT_EQ(thin.parts().size(), 2u);
	auto* divider = dynamic_cast<PointDividerPart*>(thin.part(1));
	ASSERT_NE(divider, nullptr);
	EXPECT_FALSE(divider->draggable());
	EXPECT_NE(dynamic_cast<RichPointHandlePart*>(thin.part(2)), nullptr);
	EXPECT_EQ(thin.hitTest({53, 10}, g), 0);
	RecordingDrawKit kit;
	thin.draw(kit, g);
	bool sawDivider = false;
	for (const DrawRecord& r : kit.records) {
		if (r.op == "lines" && r.points == std::vector<Point2D>{{50, 0}, {50, 100}}) {
			sawDivider = true;
		}
	}
	EXPECT_TRUE(sawDivider);

	OverlayControl thick(store);
	thick.addParts(pointParts(optionsWith({{"constraint", 1}, {"divider", 2}}), 1, kPoint, ""));
	ASSERT_EQ(thick.parts().size(), 1u);
	EXPECT_EQ(thick.hitTest({53, 10}, g), 1);
	EXPECT_EQ(thick.hitTest({57, 10}, g), 0);
	thick.penDown({53, 10}, {}, g);
	EXPECT_TRUE(thick.penMotion({63, 40}, {}, g));
	EXPECT_EQ(store.points[kPoint], (Point2D{60, 50}));
	thick.penUp({63, 40}, {}, g);
	RecordingDrawKit band;
	thick.draw(band, g);
	EXPECT_EQ(band.count("rect"), 1u);

	// A vertical constraint carries a horizontal divider.
	OverlayControl vertical(store);
	vertical.addParts(pointParts(optionsWith({{"constraint", 2}, {"divider", 2}}), 1, kPoint, ""));
	EXPECT_EQ(vertical.hitTest({10, 52}, g), 1);
}

TEST(OverlayPoint, TheLabelShowsWhileItsHandleIsHovered)
{
	Store store;
	store.points[kPoint] = {50, 50};
	OverlayControl control(store);
	control.addParts(pointParts(optionsWith({{"displayName", true}}), 1, kPoint, "Center"));
	ASSERT_EQ(control.parts().size(), 2u);
	auto* label = dynamic_cast<PointLabelPart*>(control.part(2));
	ASSERT_NE(label, nullptr);
	EXPECT_EQ(label->handlePartId, 1);
	const OverlayGeometry g = geometry();

	RecordingDrawKit hidden;
	control.draw(hidden, g);
	EXPECT_EQ(hidden.count("text"), 0u);
	EXPECT_TRUE(control.penMotion({50, 50}, {}, g));
	RecordingDrawKit shown;
	control.draw(shown, g);
	ASSERT_EQ(shown.count("text"), 1u);
	for (const DrawRecord& r : shown.records) {
		if (r.op == "text") {
			EXPECT_EQ(r.text, "Center");
			EXPECT_EQ(r.points.front(), (Point2D{60, 62}));
		}
	}

	// Without nameOnlyWhenAbove the label always draws, offset past the pin.
	OverlayControl always(store);
	always.addParts(pointParts(optionsWith({{"displayName", true}, {"nameOnlyWhenAbove", false}, {"pinDistance", 10.0}}), 1, kPoint, "Center"));
	RecordingDrawKit kit;
	always.draw(kit, g);
	EXPECT_EQ(kit.count("text"), 1u);
	// No name, no label.
	EXPECT_EQ(pointParts(optionsWith({{"displayName", true}}), 1, kPoint, "").size(), 1u);
}

TEST(OverlayPoint, AddingPointPartsNumbersAfterTheHighestPart)
{
	Store store;
	store.points[kPoint] = {50, 50};
	OverlayControl control(store);
	control.addPart(std::make_unique<PointHandlePart>(5, kPoint));
	addPointParts(control, kPoint, "Center", optionsWith({{"displayName", true}}));
	ASSERT_EQ(control.parts().size(), 3u);
	EXPECT_NE(dynamic_cast<RichPointHandlePart*>(control.part(6)), nullptr);
	EXPECT_EQ(dynamic_cast<PointLabelPart*>(control.part(7))->handlePartId, 6);
}
