// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/CurveEditor.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <numeric>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

// FxGrip's metrics, in points.
constexpr double kPointRadius = 3.5;
constexpr double kHitRadius = 6;
constexpr double kRemoveMargin = 40;
constexpr double kInset = 4;
constexpr float kBaseTone = 0.16f;
constexpr double kChipGap = 9;
constexpr double kChipPadX = 5;
constexpr double kChipPadY = 3;

OverlayColor gray(float value, float alpha = 1.0f)
{
	return {value, value, value, alpha};
}

/*! A fully saturated hue, with 0 and 1 both red. */
OverlayColor hueColor(double hue, float alpha)
{
	const auto channel = [&](double offset) {
		const double k = std::fmod(offset + hue * 6.0, 6.0);
		return static_cast<float>(1.0 - std::clamp(std::min(k, 4.0 - k), 0.0, 1.0));
	};
	return {channel(5), channel(3), channel(1), alpha};
}

OverlayColor mix(const OverlayColor& a, const OverlayColor& b, float amount)
{
	const auto blend = [&](float x, float y) { return x + (y - x) * amount; };
	return {blend(a.r, b.r), blend(a.g, b.g), blend(a.b, b.b), blend(a.a, b.a)};
}

std::optional<OverlayColor> rampColor(CurveBackground background, double fraction)
{
	const auto f = static_cast<float>(fraction);
	constexpr float alpha = 0.55f;
	switch (background) {
	case CurveBackground::HueSpectrum: return hueColor(fraction, alpha);
	case CurveBackground::LumaRamp: return gray(f, alpha);
	case CurveBackground::SaturationRamp: return OverlayColor{1.0f, 1.0f - f, 1.0f - f, alpha};
	case CurveBackground::RedRamp: return OverlayColor{f, 0, 0, alpha};
	case CurveBackground::GreenRamp: return OverlayColor{0, f, 0, alpha};
	case CurveBackground::BlueRamp: return OverlayColor{0, 0, f, alpha};
	case CurveBackground::Grid:
	case CurveBackground::AlphaChecker: break;
	}
	return std::nullopt;
}

OverlayColor paintColor(const CurvePaint& paint, double fraction)
{
	switch (paint.kind) {
	case CurvePaint::Kind::Hue: return hueColor(fraction, 0.9f);
	case CurvePaint::Kind::Color: return {paint.color.r, paint.color.g, paint.color.b, 0.9f};
	case CurvePaint::Kind::None: break;
	}
	return gray(kBaseTone, 0.0f);
}

/*! The quarter lines are the strongest, and each finer tier is dimmer. */
float gridAlpha(int line, int divisions)
{
	const int denominator = divisions / std::gcd(line, divisions);
	return denominator >= 16 ? 0.03f : denominator >= 8 ? 0.06f : 0.12f;
}

std::string formatted(const char* format, double value)
{
	char text[32];
	std::snprintf(text, sizeof text, format, value);
	return text;
}

void drawChip(DrawKit& kit, const std::string& text, const Point2D& origin, const Point2D& textSize)
{
	const Point2D corner{origin.x + textSize.x + 2 * kChipPadX, origin.y + textSize.y + 2 * kChipPadY};
	kit.setColor(gray(0.0f, 0.72f));
	kit.rectangle(origin, corner);
	kit.setColor(gray(1.0f, 0.18f));
	kit.lineLoop({origin, {corner.x, origin.y}, corner, {origin.x, corner.y}});
	kit.setColor(gray(1.0f));
	kit.text(text, {origin.x + kChipPadX, origin.y + kChipPadY}, OverlayTextAlign::LeftBottom);
}

/*! `value` held to a range whose lower end wins when the range is empty. */
double held(double value, double low, double high)
{
	return std::max(low, std::min(value, high));
}

CurveEditorStyle usable(CurveEditorStyle style)
{
	style.lineWidth = std::clamp(style.lineWidth, 0.1, 8.0);
	style.gridDivisions = std::clamp(style.gridDivisions, 1, 64);
	return style;
}

}  // namespace

CurveEditor::CurveEditor(CurveRole role, CurveDomain domain, CurveEditorStyle style)
: role_(role), domain_(domain), style_(usable(std::move(style))), curve_(CurveData::identity(role, domain))
{
}

void CurveEditor::setCurve(const CurveData& curve)
{
	CurveData next = curve.role() == role_ && curve.domain() == domain_ ? curve : CurveData(curve.points(), role_, domain_);
	if (next == curve_) {
		return;
	}
	const std::vector<Point2D> before = curve_.points();
	curve_ = std::move(next);
	const std::vector<Point2D>& after = curve_.points();
	const auto follow = [&](std::optional<std::size_t>& index) {
		// A handler that adjusts the curve during a drag moves the dragged point, which keeps its place.
		if (!index || (dragging_ && *index < after.size())) {
			return;
		}
		const auto found = std::find(after.begin(), after.end(), before[*index]);
		index = found != after.end() ? std::optional(static_cast<std::size_t>(found - after.begin())) : std::nullopt;
	};
	follow(selected_);
	follow(hovered_);
	redraw();
}

void CurveEditor::reset()
{
	curve_ = CurveData::identity(role_, domain_);
	selected_.reset();
	hovered_.reset();
	dragging_ = false;
	redraw();
	notify(true);
}

void CurveEditor::setStyle(const CurveEditorStyle& style)
{
	const CurveEditorStyle next = usable(style);
	if (next.readoutTrigger != style_.readoutTrigger) {
		hovered_.reset();
	}
	style_ = next;
	redraw();
}

void CurveEditor::setSlowDragScale(double scale) noexcept
{
	slowDragScale_ = std::clamp(scale, 0.01, 1.0);
}

// ---- Geometry -----------------------------------------------------------------------------------

RectD CurveEditor::curveBounds() const noexcept
{
	return {kInset, kInset, std::max(kInset, size().width - kInset), std::max(kInset, size().height - kInset)};
}

Point2D CurveEditor::viewPoint(const Point2D& p) const noexcept
{
	const RectD b = curveBounds();
	return {b.x1 + p.x * (b.x2 - b.x1), b.y1 + p.y * (b.y2 - b.y1)};
}

Point2D CurveEditor::curvePoint(const Point2D& p) const noexcept
{
	const RectD b = curveBounds();
	const double width = b.x2 - b.x1;
	const double height = b.y2 - b.y1;
	double x = width > 0 ? (p.x - b.x1) / width : 0.0;
	const double y = height > 0 ? (p.y - b.y1) / height : 0.0;
	x = domain_ == CurveDomain::Circular ? x - std::floor(x) : std::clamp(x, 0.0, 1.0);
	return {x, std::clamp(y, 0.0, 1.0)};
}

std::optional<std::size_t> CurveEditor::pointAt(const Point2D& position) const noexcept
{
	const std::vector<Point2D>& points = curve_.points();
	for (std::size_t i = 0; i < points.size(); ++i) {
		const Point2D at = viewPoint(points[i]);
		if (std::hypot(at.x - position.x, at.y - position.y) <= kHitRadius) {
			return i;
		}
	}
	return std::nullopt;
}

// ---- Editing ------------------------------------------------------------------------------------

bool CurveEditor::removable(std::optional<std::size_t> index) const noexcept
{
	const std::size_t count = curve_.points().size();
	if (!index || *index >= count) {
		return false;
	}
	if (domain_ == CurveDomain::Circular) {
		return count > 1;
	}
	return *index != 0 && *index != count - 1;
}

void CurveEditor::remove(std::size_t index, bool commit)
{
	std::vector<Point2D> points = curve_.points();
	points.erase(points.begin() + static_cast<std::ptrdiff_t>(index));
	hovered_.reset();
	apply(points, std::nullopt, commit);
}

void CurveEditor::apply(const std::vector<Point2D>& points, std::optional<Point2D> tracked, bool commit)
{
	curve_ = CurveData(points, role_, domain_);
	selected_.reset();
	const std::vector<Point2D>& kept = curve_.points();
	for (std::size_t i = 0; tracked && i < kept.size(); ++i) {
		if (std::abs(kept[i].x - tracked->x) < 1e-9 && std::abs(kept[i].y - tracked->y) < 1e-9) {
			selected_ = i;
			break;
		}
	}
	redraw();
	notify(commit);
}

void CurveEditor::notify(bool commit) const
{
	// The handler may replace itself or set the curve.
	const std::function<void(const CurveData&)> handler = commit ? onCommit : onEdit;
	if (handler) {
		const CurveData curve = curve_;
		handler(curve);
	}
}

void CurveEditor::mouseDown(const ViewMouse& mouse)
{
	if (mouse.modifiers.isContextMenu(macConvention)) {
		return;
	}
	if (mouse.clicks == 2) {
		reset();
		return;
	}
	const std::optional<std::size_t> hit = pointAt(mouse.position);
	if (mouse.modifiers.isDeleteClick(macConvention)) {
		if (removable(hit)) {
			remove(*hit, true);
		}
		return;
	}
	dragPosition_ = mouse.position;
	lastMouse_ = mouse.position;
	dragging_ = true;
	atPress_ = curve_;
	if (hit) {
		selected_ = hit;
		dragStart_ = curve_.points()[*hit];
		redraw();
		return;
	}
	dragStart_ = curvePoint(mouse.position);
	std::vector<Point2D> points = curve_.points();
	points.push_back(dragStart_);
	apply(points, dragStart_, false);
}

void CurveEditor::mouseDragged(const ViewMouse& mouse)
{
	if (!dragging_ || !selected_) {
		return;
	}
	// The scaled steps add up, so pressing or releasing Alt during a drag never makes the point jump.
	const double scale = mouse.modifiers.isFineDrag() ? slowDragScale_ : 1.0;
	dragPosition_.x += (mouse.position.x - lastMouse_.x) * scale;
	dragPosition_.y += (mouse.position.y - lastMouse_.y) * scale;
	lastMouse_ = mouse.position;
	const bool outside = dragPosition_.x < -kRemoveMargin || dragPosition_.y < -kRemoveMargin || dragPosition_.x > size().width + kRemoveMargin || dragPosition_.y > size().height + kRemoveMargin;
	if (outside && removable(selected_)) {
		remove(*selected_, false);
		return;
	}
	Point2D moved = curvePoint(dragPosition_);
	if (mouse.modifiers.isConstrain()) {
		if (std::abs(moved.x - dragStart_.x) >= std::abs(moved.y - dragStart_.y)) {
			moved.y = dragStart_.y;
		} else {
			moved.x = dragStart_.x;
		}
	}
	std::vector<Point2D> points = curve_.points();
	if (domain_ == CurveDomain::Linear && (*selected_ == 0 || *selected_ == points.size() - 1)) {
		moved.x = points[*selected_].x;
	}
	points[*selected_] = moved;
	apply(points, moved, false);
}

void CurveEditor::mouseUp(const ViewMouse&)
{
	if (std::exchange(dragging_, false) && curve_ != atPress_) {
		notify(true);
	}
}

void CurveEditor::mouseMoved(const ViewMouse& mouse)
{
	switch (style_.readoutTrigger) {
	case CurveReadoutTrigger::ActivePoint: return;
	case CurveReadoutTrigger::ActiveAndHover: break;
	case CurveReadoutTrigger::ActiveAndModifierHover:
		if (!mouse.modifiers.isDeleteClick(macConvention)) {
			hover(std::nullopt);
			return;
		}
		break;
	}
	hover(pointAt(mouse.position));
}

void CurveEditor::mouseExited()
{
	hover(std::nullopt);
}

void CurveEditor::hover(std::optional<std::size_t> index)
{
	if (index != hovered_) {
		hovered_ = index;
		redraw();
	}
}

bool CurveEditor::keyDown(int keySymbol, OverlayModifiers)
{
	if (!overlayIsDeleteKey(keySymbol) || !removable(selected_)) {
		return false;
	}
	remove(*selected_, true);
	return true;
}

std::vector<ViewMenuItem> CurveEditor::menu(const Point2D& position)
{
	std::vector<ViewMenuItem> rows;
	if (const std::optional<std::size_t> hit = pointAt(position)) {
		const Point2D target = curve_.points()[*hit];
		rows.push_back({"Delete Point", removable(hit), [this, target] {
			// The curve may have changed while the menu was open.
			const std::vector<Point2D>& points = curve_.points();
			const auto found = std::find(points.begin(), points.end(), target);
			const auto index = static_cast<std::size_t>(found - points.begin());
			if (removable(index)) {
				remove(index, true);
			}
		}});
		rows.push_back({});
	}
	rows.push_back({"Reset Curve", true, [this] { reset(); }});
	return rows;
}

// ---- Readout ------------------------------------------------------------------------------------

std::string CurveEditor::component(double value, bool isX) const
{
	switch (style_.readoutUnits) {
	case CurveReadoutUnits::Normalized: return formatted("%.2f", value);
	case CurveReadoutUnits::Percent: return formatted("%.0f%%", value * 100.0);
	case CurveReadoutUnits::DomainAware:
		if (isX && domain_ == CurveDomain::Circular) {
			return formatted("%.0f\xC2\xB0", value * 360.0);
		}
		break;
	case CurveReadoutUnits::EightBit: break;
	}
	return std::to_string(std::lround(value * 255.0));
}

std::string CurveEditor::readoutText(const Point2D& p) const
{
	return component(p.x, true) + ", " + component(p.y, false);
}

std::string CurveEditor::toolTip() const
{
	const std::optional<std::size_t> index = readoutPoint();
	return style_.readout == CurveReadout::SystemTooltip && index ? readoutText(curve_.points()[*index]) : std::string();
}

// ---- Drawing ------------------------------------------------------------------------------------

void CurveEditor::draw(DrawKit& kit)
{
	const RectD bounds = curveBounds();
	kit.setStipple(OverlayStipple::Solid);
	kit.setLineWidth(1);
	drawBackground(kit, bounds);
	drawGrid(kit, bounds);
	drawCurve(kit, bounds);
	drawPoints(kit);
	drawReadout(kit, bounds);
}

void CurveEditor::drawBackground(DrawKit& kit, const RectD& bounds) const
{
	kit.setColor(gray(kBaseTone));
	kit.rectangle({0, 0}, {size().width, size().height});
	const double width = bounds.x2 - bounds.x1;
	const double height = bounds.y2 - bounds.y1;
	std::vector<std::pair<double, CurvePaint>> stops;
	for (const auto& [at, paint] : {std::pair{0.0, style_.bottom}, std::pair{0.5, style_.center}, std::pair{1.0, style_.top}}) {
		if (paint) {
			stops.emplace_back(at, *paint);
		}
	}
	if (!stops.empty()) {
		const bool hue = std::any_of(stops.begin(), stops.end(), [](const auto& stop) { return stop.second.kind == CurvePaint::Kind::Hue; });
		const int columns = hue ? 64 : 1;
		const int rows = stops.size() > 1 ? 32 : 1;
		for (int row = 0; row < rows; ++row) {
			const double y = rows > 1 ? static_cast<double>(row) / (rows - 1) : 0.0;
			// The two stops around this row. Rows past an outer stop hold its color.
			std::size_t upper = 0;
			while (upper + 1 < stops.size() && stops[upper].first < y) {
				++upper;
			}
			const std::size_t lower = upper == 0 ? 0 : upper - 1;
			const double span = stops[upper].first - stops[lower].first;
			const auto amount = static_cast<float>(span > 0 ? std::clamp((y - stops[lower].first) / span, 0.0, 1.0) : 0.0);
			for (int column = 0; column < columns; ++column) {
				const double x = columns > 1 ? static_cast<double>(column) / (columns - 1) : 0.0;
				kit.setColor(mix(paintColor(stops[lower].second, x), paintColor(stops[upper].second, x), amount));
				kit.rectangle({bounds.x1 + width * column / columns, bounds.y1 + height * row / rows}, {bounds.x1 + width * (column + 1) / columns, bounds.y1 + height * (row + 1) / rows});
			}
		}
		return;
	}
	if (style_.background == CurveBackground::AlphaChecker) {
		constexpr double square = 6;
		kit.setColor(gray(0.35f));
		for (int row = 0; row * square < height; ++row) {
			for (int column = row % 2; column * square < width; column += 2) {
				const Point2D corner{bounds.x1 + column * square, bounds.y1 + row * square};
				kit.rectangle(corner, {std::min(corner.x + square, bounds.x2), std::min(corner.y + square, bounds.y2)});
			}
		}
		return;
	}
	constexpr int bands = 64;
	for (int band = 0; band < bands; ++band) {
		const std::optional<OverlayColor> color = rampColor(style_.background, static_cast<double>(band) / (bands - 1));
		if (!color) {
			return;
		}
		kit.setColor(*color);
		kit.rectangle({bounds.x1 + width * band / bands, bounds.y1}, {bounds.x1 + width * (band + 1) / bands, bounds.y2});
	}
}

void CurveEditor::drawGrid(DrawKit& kit, const RectD& bounds) const
{
	const int divisions = style_.gridDivisions;
	for (int line = 1; line < divisions; ++line) {
		const Point2D at = viewPoint({static_cast<double>(line) / divisions, static_cast<double>(line) / divisions});
		kit.setColor(gray(1.0f, gridAlpha(line, divisions)));
		kit.lines({{at.x, bounds.y1}, {at.x, bounds.y2}, {bounds.x1, at.y}, {bounds.x2, at.y}});
	}
}

void CurveEditor::drawCurve(DrawKit& kit, const RectD& bounds) const
{
	const auto count = static_cast<std::size_t>(std::max(8.0, bounds.x2 - bounds.x1));
	std::vector<float> table(count);
	curve_.buildLut(table);
	std::vector<Point2D> line(count);
	for (std::size_t i = 0; i < count; ++i) {
		line[i] = viewPoint({static_cast<double>(i) / static_cast<double>(count - 1), table[i]});
	}
	kit.setLineWidth(static_cast<float>(style_.lineWidth));
	if (style_.hueLine) {
		for (std::size_t i = 1; i < count; ++i) {
			kit.setColor(hueColor(static_cast<double>(i) / static_cast<double>(count - 1), 1.0f));
			kit.lines({line[i - 1], line[i]});
		}
	} else {
		kit.setColor(style_.lineColor);
		kit.lineStrip(line);
	}
	kit.setLineWidth(1);
}

void CurveEditor::drawPoints(DrawKit& kit) const
{
	constexpr int sides = 16;
	const std::vector<Point2D>& points = curve_.points();
	for (std::size_t i = 0; i < points.size(); ++i) {
		const Point2D center = viewPoint(points[i]);
		std::vector<Point2D> disc(sides);
		for (int side = 0; side < sides; ++side) {
			const double angle = 2 * std::numbers::pi * side / sides;
			disc[static_cast<std::size_t>(side)] = {center.x + kPointRadius * std::cos(angle), center.y + kPointRadius * std::sin(angle)};
		}
		kit.setColor(selected_ == i ? kit.standardColor(OverlayColorRole::Active) : gray(1.0f));
		kit.polygon(disc);
	}
}

void CurveEditor::drawReadout(DrawKit& kit, const RectD& bounds) const
{
	const std::optional<std::size_t> index = readoutPoint();
	if (!index) {
		return;
	}
	const Point2D value = curve_.points()[*index];
	const Point2D at = viewPoint(value);
	const auto chipSize = [&](const std::string& text) {
		const Point2D size = kit.textSize(text);
		return Point2D{size.x + 2 * kChipPadX, size.y + 2 * kChipPadY};
	};
	switch (style_.readout) {
	case CurveReadout::None:
	case CurveReadout::SystemTooltip: return;
	case CurveReadout::FloatingChip: {
		const std::string text = readoutText(value);
		const Point2D chip = chipSize(text);
		// Above and right of the point, and on its other side at an edge.
		Point2D origin{at.x + kChipGap, at.y + kChipGap};
		if (origin.x + chip.x > bounds.x2) {
			origin.x = at.x - kChipGap - chip.x;
		}
		if (origin.y + chip.y > bounds.y2) {
			origin.y = at.y - kChipGap - chip.y;
		}
		drawChip(kit, text, {std::max(bounds.x1, origin.x), std::max(bounds.y1, origin.y)}, kit.textSize(text));
		return;
	}
	case CurveReadout::Axis: {
		kit.setColor(gray(1.0f, 0.5f));
		kit.setStipple(OverlayStipple::Dot);
		kit.lines({{at.x, bounds.y1}, at, {bounds.x1, at.y}, at});
		kit.setStipple(OverlayStipple::Solid);
		const std::string x = component(value.x, true);
		const std::string y = component(value.y, false);
		const Point2D xChip = chipSize(x);
		const Point2D yChip = chipSize(y);
		drawChip(kit, x, {held(at.x - xChip.x / 2, bounds.x1, bounds.x2 - xChip.x), bounds.y1 + 1}, kit.textSize(x));
		drawChip(kit, y, {bounds.x1 + 1, held(at.y - yChip.y / 2, bounds.y1, bounds.y2 - yChip.y)}, kit.textSize(y));
		return;
	}
	case CurveReadout::Corner: {
		const std::string text = readoutText(value);
		drawChip(kit, text, {bounds.x1 + 4, bounds.y2 - 4 - chipSize(text).y}, kit.textSize(text));
		return;
	}
	}
}

OFXGRIP_NAMESPACE_END
