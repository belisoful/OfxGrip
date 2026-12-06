// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/OverlayPoint.hpp>

#include <algorithm>
#include <cmath>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr double kPi = 3.14159265358979323846;
// The thick divider's half width, in screen pixels.
constexpr double kThickDividerHalfWidth = 2.0;

const Value* find(const std::map<std::string, Value>& meta, std::string_view key)
{
	const auto it = meta.find(std::string(key));
	return it != meta.end() ? &it->second : nullptr;
}

bool isNumber(const Value& value) noexcept
{
	return value.is<double>() || value.is<int>() || value.is<bool>();
}

double number(const std::map<std::string, Value>& meta, std::string_view key, double fallback)
{
	const Value* value = find(meta, key);
	return value != nullptr && isNumber(*value) ? value->toDouble(fallback) : fallback;
}

bool flag(const std::map<std::string, Value>& meta, std::string_view key, bool fallback)
{
	const Value* value = find(meta, key);
	return value != nullptr && isNumber(*value) ? value->toDouble() != 0.0 : fallback;
}

std::optional<OverlayColor> colour(const std::map<std::string, Value>& meta, std::string_view key)
{
	const Value* value = find(meta, key);
	if (value == nullptr) {
		return std::nullopt;
	}
	if (const RGBA* c = value->tryAs<RGBA>()) {
		return OverlayColor{static_cast<float>(c->r), static_cast<float>(c->g), static_cast<float>(c->b), static_cast<float>(c->a)};
	}
	if (const RGB* c = value->tryAs<RGB>()) {
		return OverlayColor{static_cast<float>(c->r), static_cast<float>(c->g), static_cast<float>(c->b), 1.0f};
	}
	if (const Point3D* c = value->tryAs<Point3D>()) {
		return OverlayColor{static_cast<float>(c->x), static_cast<float>(c->y), static_cast<float>(c->z), 1.0f};
	}
	return std::nullopt;
}

Point2D fromFraction(const RectD& image, double fx, double fy) noexcept
{
	return {image.x1 + fx * (image.x2 - image.x1), image.y1 + fy * (image.y2 - image.y1)};
}

OverlayColor withAlpha(OverlayColor color, float alpha) noexcept
{
	color.a = alpha;
	return color;
}

}  // namespace

// ---- options ------------------------------------------------------------------------------------

PointOptions PointOptions::fromMeta(const std::map<std::string, Value>& meta)
{
	PointOptions o;
	o.rangeMinX = number(meta, kPointKeyRangeMinX, o.rangeMinX);
	o.rangeMaxX = number(meta, kPointKeyRangeMaxX, o.rangeMaxX);
	o.rangeMinY = number(meta, kPointKeyRangeMinY, o.rangeMinY);
	o.rangeMaxY = number(meta, kPointKeyRangeMaxY, o.rangeMaxY);
	o.coordinateMapping = number(meta, kPointKeyCoordinateMapping, 0.0) == 1.0 ? PointCoordinateMapping::QuartzComposer : PointCoordinateMapping::Pixel;
	o.compensateFrameMargin = flag(meta, kPointKeyCompensateFrameMargin, o.compensateFrameMargin);
	o.controlSize = std::max(0.0, number(meta, kPointKeyControlSize, o.controlSize));
	o.controlColor = colour(meta, kPointKeyControlColor);
	o.pinDistance = number(meta, kPointKeyPinDistance, o.pinDistance);
	o.pinAngle = number(meta, kPointKeyPinAngle, o.pinAngle);
	o.displayName = flag(meta, kPointKeyDisplayName, o.displayName);
	o.nameOnlyWhenAbove = flag(meta, kPointKeyNameOnlyWhenAbove, o.nameOnlyWhenAbove);
	o.mouseSpeed = number(meta, kPointKeyMouseSpeed, o.mouseSpeed);
	if (!(o.mouseSpeed > 0.0)) {
		o.mouseSpeed = 1.0;
	}
	o.mouseSpeedShiftOnly = flag(meta, kPointKeyMouseSpeedShiftOnly, o.mouseSpeedShiftOnly);
	if (const Value* image = find(meta, kPointKeyBackgroundImage); image != nullptr && image->is<std::string>()) {
		o.backgroundImage = image->as<std::string>();
	}
	o.backgroundImageSize = number(meta, kPointKeyBackgroundImageSize, o.backgroundImageSize);
	o.backgroundImageX = number(meta, kPointKeyBackgroundImageX, o.backgroundImageX);
	o.backgroundImageY = number(meta, kPointKeyBackgroundImageY, o.backgroundImageY);
	switch (static_cast<int>(number(meta, kPointKeyConstraint, 0.0))) {
	case 1: o.constraint = PointConstraint::Horizontal; break;
	case 2: o.constraint = PointConstraint::Vertical; break;
	case 3: o.constraint = PointConstraint::Distance; break;
	default: o.constraint = PointConstraint::AnyDirection; break;
	}
	switch (static_cast<int>(number(meta, kPointKeyDivider, 0.0))) {
	case 1: o.divider = PointDivider::ThinWithControl; break;
	case 2: o.divider = PointDivider::ThickWithoutControl; break;
	default: o.divider = PointDivider::None; break;
	}
	o.distanceFromX = number(meta, kPointKeyDistanceFromX, o.distanceFromX);
	o.distanceFromY = number(meta, kPointKeyDistanceFromY, o.distanceFromY);
	o.maxDistance = number(meta, kPointKeyMaxDistance, o.maxDistance);
	o.distanceShiftOneAxis = flag(meta, kPointKeyDistanceShiftOneAxis, o.distanceShiftOneAxis);
	return o;
}

Point2D PointOptions::constrain(const Point2D& anchor, const Point2D& target, bool shift, const RectD& image) const noexcept
{
	Point2D out = target;
	switch (constraint) {
	case PointConstraint::Horizontal:
		out.y = anchor.y;
		break;
	case PointConstraint::Vertical:
		out.x = anchor.x;
		break;
	case PointConstraint::Distance: {
		const Point2D center = fromFraction(image, distanceFromX, distanceFromY);
		Point2D offset{out.x - center.x, out.y - center.y};
		if (shift && distanceShiftOneAxis) {
			if (std::abs(offset.x) >= std::abs(offset.y)) {
				offset.y = 0.0;
			} else {
				offset.x = 0.0;
			}
		}
		const double radius = maxDistance * (image.x2 - image.x1);
		const double length = std::hypot(offset.x, offset.y);
		if (length > radius && length > 0.0) {
			offset = {offset.x * radius / length, offset.y * radius / length};
		}
		out = {center.x + offset.x, center.y + offset.y};
		break;
	}
	case PointConstraint::AnyDirection:
		break;
	}
	const Point2D low = fromFraction(image, rangeMinX, rangeMinY);
	const Point2D high = fromFraction(image, rangeMaxX, rangeMaxY);
	out.x = std::min(std::max(out.x, low.x), high.x);
	out.y = std::min(std::max(out.y, low.y), high.y);
	return out;
}

// ---- rich handle --------------------------------------------------------------------------------

Point2D RichPointHandlePart::pinOffset(const OverlayGeometry& geometry) const noexcept
{
	if (!options_.displayAsPin()) {
		return {0, 0};
	}
	const double radians = options_.pinAngle * kPi / 180.0;
	const double distance = options_.pinDistance * geometry.unitsPerPixel();
	return {distance * std::cos(radians), distance * std::sin(radians)};
}

bool RichPointHandlePart::handlePoint(const OverlayGeometry& geometry, Point2D& out) const
{
	Point2D value;
	if (!control()->parameters().getPoint(parameter(), geometry.time, value)) {
		return false;
	}
	const Point2D offset = pinOffset(geometry);
	out = {value.x + offset.x, value.y + offset.y};
	return true;
}

bool RichPointHandlePart::hitTest(const Point2D& canvasPoint, const OverlayGeometry& geometry)
{
	Point2D handle;
	if (!handlePoint(geometry, handle)) {
		return false;
	}
	const double radius = hitRadius * geometry.unitsPerPixel();
	const double dx = canvasPoint.x - handle.x;
	const double dy = canvasPoint.y - handle.y;
	return dx * dx + dy * dy <= radius * radius;
}

bool RichPointHandlePart::handlesConstrainDrag() const
{
	return options_.mouseSpeedShiftOnly || (options_.constraint == PointConstraint::Distance && options_.distanceShiftOneAxis);
}

bool RichPointHandlePart::penDown(const Point2D&, OverlayModifiers, const OverlayGeometry& geometry)
{
	Point2D value;
	dragging_ = control()->parameters().getPoint(parameter(), geometry.time, value);
	anchor_ = value;
	virtual_ = value;
	return false;
}

bool RichPointHandlePart::drag(const Point2D&, const Point2D& canvasDelta, OverlayModifiers modifiers, const OverlayGeometry& geometry)
{
	if (!dragging_) {
		penDown({}, modifiers, geometry);
		if (!dragging_) {
			return false;
		}
	}
	const bool shift = modifiers.isConstrain();
	const double speed = !options_.mouseSpeedShiftOnly || shift ? options_.mouseSpeed : 1.0;
	virtual_ = {virtual_.x + canvasDelta.x * speed, virtual_.y + canvasDelta.y * speed};
	return control()->parameters().setPoint(parameter(), geometry.time, options_.constrain(anchor_, virtual_, shift, geometry.imageBounds));
}

void RichPointHandlePart::draw(DrawKit& kit, bool selected, const OverlayGeometry& geometry)
{
	Point2D handle;
	if (!handlePoint(geometry, handle)) {
		return;
	}
	if (options_.displayAsPin()) {
		const Point2D offset = pinOffset(geometry);
		kit.setColor(outlineColor());
		kit.lines({{handle.x - offset.x, handle.y - offset.y}, handle});
	}
	const double halfSide = effectiveHandleRadius();
	if (!options_.controlColor) {
		drawHandle(kit, handle, halfSide, selected, geometry);
		return;
	}
	const double half = halfSide * geometry.unitsPerPixel();
	const Point2D ll{handle.x - half, handle.y - half};
	const Point2D ur{handle.x + half, handle.y + half};
	kit.setColor(withAlpha(*options_.controlColor, selected ? 0.5f : 0.25f));
	kit.rectangle(ll, ur);
	kit.setColor(withAlpha(*options_.controlColor, 1.0f));
	kit.lineLoop({ll, {ur.x, ll.y}, ur, {ll.x, ur.y}});
}

// ---- divider ------------------------------------------------------------------------------------

bool PointDividerPart::hitTest(const Point2D& canvasPoint, const OverlayGeometry& geometry)
{
	Point2D handle;
	if (!draggable_ || !handlePoint(geometry, handle)) {
		return false;
	}
	// A horizontally moving point carries a vertical divider, and the reverse.
	const bool vertical = options().constraint == PointConstraint::Horizontal;
	const double distance = vertical ? std::abs(canvasPoint.x - handle.x) : std::abs(canvasPoint.y - handle.y);
	return distance <= lineHitRadius * geometry.unitsPerPixel();
}

void PointDividerPart::draw(DrawKit& kit, bool selected, const OverlayGeometry& geometry)
{
	Point2D handle;
	if (!handlePoint(geometry, handle)) {
		return;
	}
	const RectD& image = geometry.imageBounds;
	const bool vertical = options().constraint == PointConstraint::Horizontal;
	const Point2D start = vertical ? Point2D{handle.x, image.y1} : Point2D{image.x1, handle.y};
	const Point2D end = vertical ? Point2D{handle.x, image.y2} : Point2D{image.x2, handle.y};
	if (draggable_) {
		const double half = kThickDividerHalfWidth * geometry.unitsPerPixel();
		kit.setColor(fillColor(selected));
		if (vertical) {
			kit.rectangle({start.x - half, start.y}, {end.x + half, end.y});
		} else {
			kit.rectangle({start.x, start.y - half}, {end.x, end.y + half});
		}
	}
	kit.setColor(options().controlColor ? withAlpha(*options().controlColor, 1.0f) : outlineColor());
	kit.lines({start, end});
}

// ---- label --------------------------------------------------------------------------------------

bool PointLabelPart::visible() const noexcept
{
	if (!nameOnlyWhenAbove) {
		return true;
	}
	return handlePartId != 0 && (control()->hoveredPart() == handlePartId || control()->activePart() == handlePartId);
}

void PointLabelPart::draw(DrawKit& kit, bool selected, const OverlayGeometry& geometry)
{
	if (visible()) {
		HudPart::draw(kit, selected, geometry);
	}
}

// ---- composites ---------------------------------------------------------------------------------

std::vector<std::unique_ptr<OverlayPart>> pointParts(const PointOptions& options, int firstPartId, ParameterId parameter, const std::string& name)
{
	std::vector<std::unique_ptr<OverlayPart>> parts;
	int id = firstPartId;
	const bool thick = options.axisConstrained() && options.divider == PointDivider::ThickWithoutControl;
	int tracked = 0;
	double halfSide = 4.0;
	if (options.axisConstrained() && options.divider != PointDivider::None) {
		if (thick) {
			tracked = id;
		}
		parts.push_back(std::make_unique<PointDividerPart>(id++, parameter, options, thick));
	}
	if (!thick) {
		auto handle = std::make_unique<RichPointHandlePart>(id, parameter, options);
		tracked = id++;
		halfSide = handle->effectiveHandleRadius();
		parts.push_back(std::move(handle));
	}
	if (options.displayName && !name.empty()) {
		auto label = std::make_unique<PointLabelPart>(id++, name);
		label->anchor = parameter;
		label->handlePartId = tracked;
		label->nameOnlyWhenAbove = options.nameOnlyWhenAbove;
		// Above and to the right of the handle, clear of the pin.
		const double radians = options.pinAngle * kPi / 180.0;
		const Point2D pin = options.displayAsPin() ? Point2D{options.pinDistance * std::cos(radians), options.pinDistance * std::sin(radians)} : Point2D{0, 0};
		label->canvasOffset = {pin.x + halfSide + 6.0, pin.y + halfSide + 8.0};
		parts.push_back(std::move(label));
	}
	return parts;
}

void addPointParts(OverlayControl& control, ParameterId parameter, const std::string& name, const PointOptions& options)
{
	int highest = 0;
	for (const auto& part : control.parts()) {
		highest = std::max(highest, part->partId());
	}
	control.addParts(pointParts(options, highest + 1, parameter, name));
}

OFXGRIP_NAMESPACE_END
