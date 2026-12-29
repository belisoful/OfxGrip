// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/OverlayPath.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr double kPi = 3.14159265358979323846;
// A tangent this short counts as retracted: that side of the vertex is straight.
constexpr double kRetracted = 1e-6;

double length(const Point2D& v) noexcept
{
	return std::hypot(v.x, v.y);
}

double distanceSquared(const Point2D& a, const Point2D& b) noexcept
{
	const double dx = a.x - b.x;
	const double dy = a.y - b.y;
	return dx * dx + dy * dy;
}

bool hasTangents(PathStyle style) noexcept
{
	return style == PathStyle::Bezier || style == PathStyle::SuperEllipse;
}

Point2D tip(const PathVertex& vertex, bool outgoing) noexcept
{
	const Point2D& t = outgoing ? vertex.outTangent : vertex.inTangent;
	return {vertex.location.x + t.x, vertex.location.y + t.y};
}

}  // namespace

PathPart::PathPart(int partId, ParameterId path, std::uint8_t opts) : OverlayPart(partId), options(opts), path_(path) {}

PathPart::PathPart(int partId, std::vector<ParameterId> locations, bool closed, std::uint8_t opts)
: OverlayPart(partId), options(opts), locations_(std::move(locations)), closed_(closed)
{
}

PathStyle PathPart::styleAt(std::size_t index) const noexcept
{
	if (index < styles.size()) {
		return styles[index];
	}
	const bool tangents = (index < inTangents.size() && inTangents[index] != kParameterIdNone) || (index < outTangents.size() && outTangents[index] != kParameterIdNone);
	return tangents ? PathStyle::Bezier : PathStyle::Linear;
}

bool PathPart::read(Time time, PathData& out) const
{
	OverlayParameters& parameters = control()->parameters();
	if (usesPathParameter()) {
		return parameters.getPath(path_, time, out);
	}
	std::vector<PathVertex> vertices(locations_.size());
	for (std::size_t i = 0; i < locations_.size(); ++i) {
		PathVertex& vertex = vertices[i];
		if (!parameters.getPoint(locations_[i], time, vertex.location)) {
			return false;
		}
		// A missing tangent or weight parameter reads as zero.
		if (i < inTangents.size() && inTangents[i] != kParameterIdNone) {
			parameters.getPoint(inTangents[i], time, vertex.inTangent);
		}
		if (i < outTangents.size() && outTangents[i] != kParameterIdNone) {
			parameters.getPoint(outTangents[i], time, vertex.outTangent);
		}
		if (i < splineWeights.size() && splineWeights[i] != kParameterIdNone) {
			parameters.getNumber(splineWeights[i], time, vertex.splineWeight);
		}
		vertex.style = styleAt(i);
	}
	out = PathData(vertices, closed_);
	return true;
}

// ---- hit testing --------------------------------------------------------------------------------

bool PathPart::hitTest(const Point2D& canvasPoint, const OverlayGeometry& geometry)
{
	hit_ = Target::None;
	hitIndex_ = -1;
	PathData path;
	if (!read(geometry.time, path)) {
		return false;
	}
	const bool draws = has(PathPartOption::Drawing) && usesPathParameter() && !path.closed();
	if (path.empty()) {
		hit_ = draws ? Target::Empty : Target::None;
		return draws;
	}
	const std::vector<PathVertex>& vertices = path.vertices();
	const double handleReach = vertexHitRadius * geometry.unitsPerPixel();
	if (has(PathPartOption::VertexHandles)) {
		double best = handleReach * handleReach;
		for (std::size_t i = 0; i < vertices.size(); ++i) {
			const double d = distanceSquared(canvasPoint, vertices[i].location);
			if (d <= best) {
				best = d;
				hit_ = Target::Vertex;
				hitIndex_ = static_cast<int>(i);
			}
		}
		if (hit_ == Target::Vertex) {
			return true;
		}
	}
	if (has(PathPartOption::TangentHandles)) {
		double best = handleReach * handleReach;
		for (std::size_t i = 0; i < vertices.size(); ++i) {
			if (!hasTangents(vertices[i].style)) {
				continue;
			}
			for (const bool outgoing : {false, true}) {
				const double d = distanceSquared(canvasPoint, tip(vertices[i], outgoing));
				if (d <= best) {
					best = d;
					hit_ = outgoing ? Target::OutTangent : Target::InTangent;
					hitIndex_ = static_cast<int>(i);
				}
			}
		}
		if (hit_ != Target::None) {
			return true;
		}
	}
	if (has(PathPartOption::BodyDrag) || has(PathPartOption::Editable)) {
		const std::vector<Point2D> flat = path.flattened(stepsPerSegment);
		const double reach = hitRadius * geometry.unitsPerPixel();
		for (std::size_t i = 0; i + 1 < flat.size(); ++i) {
			if (overlayDistanceSquaredToSegment(canvasPoint, flat[i], flat[i + 1]) <= reach * reach) {
				hit_ = Target::Segment;
				return true;
			}
		}
	}
	hit_ = draws ? Target::Empty : Target::None;
	return draws;
}

// ---- presses and keys ---------------------------------------------------------------------------

bool PathPart::penDown(const Point2D& canvasPoint, OverlayModifiers modifiers, const OverlayGeometry& geometry)
{
	active_ = hit_;
	activeIndex_ = hitIndex_;
	if (hit_ == Target::Vertex) {
		selected_ = hitIndex_;
		if (has(PathPartOption::Editable) && modifiers.isDeleteClick(control()->macConvention)) {
			active_ = Target::None;
			activeIndex_ = -1;
			return removeSelected(geometry.time);
		}
		return has(PathPartOption::Drawing) && hitIndex_ == 0 && closeAt(geometry.time);
	}
	if (hit_ == Target::Empty) {
		return appendAt(geometry.time, canvasPoint);
	}
	if (hit_ == Target::Segment && has(PathPartOption::Editable)) {
		return insertAt(geometry.time, canvasPoint);
	}
	return false;
}

bool PathPart::doubleClick(const Point2D&, OverlayModifiers, const OverlayGeometry& geometry)
{
	if (!has(PathPartOption::Editable) || hit_ != Target::Vertex || hitIndex_ < 0) {
		return false;
	}
	return toggleCorner(geometry.time, static_cast<std::size_t>(hitIndex_));
}

bool PathPart::keyDown(int keySymbol, OverlayModifiers, const OverlayGeometry& geometry)
{
	if (!has(PathPartOption::Editable) || !overlayIsDeleteKey(keySymbol)) {
		return false;
	}
	return removeSelected(geometry.time);
}

// ---- drags --------------------------------------------------------------------------------------

bool PathPart::drag(const Point2D& canvasPoint, const Point2D& canvasDelta, OverlayModifiers modifiers, const OverlayGeometry& geometry)
{
	switch (active_) {
	case Target::Vertex: {
		PathData path;
		if (activeIndex_ < 0 || !read(geometry.time, path) || static_cast<std::size_t>(activeIndex_) >= path.vertices().size()) {
			return false;
		}
		const std::size_t index = static_cast<std::size_t>(activeIndex_);
		const PathVertex before = path.vertices()[index];
		PathVertex after = before;
		after.location = canvasPoint;
		return writeVertex(geometry.time, index, before, after);
	}
	case Target::InTangent:
	case Target::OutTangent:
		return activeIndex_ >= 0 && dragTangent(geometry.time, static_cast<std::size_t>(activeIndex_), active_ == Target::OutTangent, canvasPoint, modifiers);
	case Target::Segment:
		return has(PathPartOption::BodyDrag) && translate(geometry.time, canvasDelta);
	case Target::Empty:
	case Target::None:
		break;
	}
	return false;
}

bool PathPart::writeVertex(Time time, std::size_t index, const PathVertex& before, const PathVertex& after)
{
	OverlayParameters& parameters = control()->parameters();
	if (usesPathParameter()) {
		PathData path;
		if (!parameters.getPath(path_, time, path) || index >= path.vertices().size()) {
			return false;
		}
		return parameters.setPath(path_, time, path.replacing(index, after));
	}
	bool ok = true;
	if (!(after.location == before.location)) {
		ok = index < locations_.size() && parameters.setPoint(locations_[index], time, after.location) && ok;
	}
	if (!(after.inTangent == before.inTangent)) {
		ok = index < inTangents.size() && inTangents[index] != kParameterIdNone && parameters.setPoint(inTangents[index], time, after.inTangent) && ok;
	}
	if (!(after.outTangent == before.outTangent)) {
		ok = index < outTangents.size() && outTangents[index] != kParameterIdNone && parameters.setPoint(outTangents[index], time, after.outTangent) && ok;
	}
	if (after.style != before.style) {
		while (styles.size() <= index) {
			styles.push_back(styleAt(styles.size()));
		}
		styles[index] = after.style;
	}
	return ok;
}

bool PathPart::translate(Time time, const Point2D& delta)
{
	OverlayParameters& parameters = control()->parameters();
	if (usesPathParameter()) {
		PathData path;
		return parameters.getPath(path_, time, path) && parameters.setPath(path_, time, path.translated(delta));
	}
	bool moved = !locations_.empty();
	for (const ParameterId id : locations_) {
		Point2D location;
		if (!parameters.getPoint(id, time, location)) {
			return false;
		}
		moved = parameters.setPoint(id, time, {location.x + delta.x, location.y + delta.y}) && moved;
	}
	return moved;
}

bool PathPart::dragTangent(Time time, std::size_t index, bool outgoing, const Point2D& canvasPoint, OverlayModifiers modifiers)
{
	PathData path;
	if (!read(time, path) || index >= path.vertices().size()) {
		return false;
	}
	const PathVertex before = path.vertices()[index];
	PathVertex after = before;
	Point2D& dragged = outgoing ? after.outTangent : after.inTangent;
	Point2D& opposite = outgoing ? after.inTangent : after.outTangent;
	if (modifiers.isDeleteClick(control()->macConvention)) {
		dragged = {0, 0};
		return writeVertex(time, index, before, after);
	}
	Point2D vector{canvasPoint.x - before.location.x, canvasPoint.y - before.location.y};
	if (modifiers.isConstrain()) {
		const double span = length(vector);
		if (span >= 1e-9) {
			const double snapped = std::round(std::atan2(vector.y, vector.x) / (kPi / 4.0)) * (kPi / 4.0);
			vector = {std::cos(snapped) * span, std::sin(snapped) * span};
		}
	}
	dragged = vector;
	// The opposite tangent turns to stay collinear and keeps its own length; Alt breaks the pair.
	const double draggedLength = length(vector);
	const double oppositeLength = length(opposite);
	if (!modifiers.isFineDrag() && draggedLength >= 1e-9 && oppositeLength >= 1e-9) {
		opposite = {-vector.x / draggedLength * oppositeLength, -vector.y / draggedLength * oppositeLength};
	}
	return writeVertex(time, index, before, after);
}

// ---- edits --------------------------------------------------------------------------------------

bool PathPart::appendAt(Time time, const Point2D& canvasPoint)
{
	OverlayParameters& parameters = control()->parameters();
	PathData path;
	if (!parameters.getPath(path_, time, path)) {
		return false;
	}
	PathVertex vertex;
	vertex.location = canvasPoint;
	vertex.style = PathStyle::Linear;
	const std::size_t index = path.vertices().size();
	if (!parameters.setPath(path_, time, path.inserting(vertex, index))) {
		return false;
	}
	// The new vertex takes the rest of the press, so a drag places it.
	selected_ = static_cast<int>(index);
	active_ = Target::Vertex;
	activeIndex_ = selected_;
	return true;
}

bool PathPart::closeAt(Time time)
{
	OverlayParameters& parameters = control()->parameters();
	PathData path;
	return usesPathParameter() && parameters.getPath(path_, time, path) && !path.closed() && path.vertices().size() > 2 && parameters.setPath(path_, time, path.withClosed(true));
}

bool PathPart::insertAt(Time time, const Point2D& canvasPoint)
{
	OverlayParameters& parameters = control()->parameters();
	PathData path;
	if (!usesPathParameter() || !parameters.getPath(path_, time, path) || path.vertices().size() < 2) {
		return false;
	}
	const std::vector<CubicSegment> segments = path.cubicSegments();
	std::size_t bestSegment = 0;
	Point2D bestPoint = canvasPoint;
	double best = std::numeric_limits<double>::infinity();
	// The press projects onto each chord of the sampled curve, which is exact on a straight
	// segment, whose cubic parameter does not advance evenly along it.
	const unsigned steps = stepsPerSegment > 0 ? stepsPerSegment * 4 : 64;
	for (std::size_t s = 0; s < segments.size(); ++s) {
		Point2D a = segments[s].at(0.0);
		for (unsigned step = 1; step <= steps; ++step) {
			const Point2D b = segments[s].at(static_cast<double>(step) / static_cast<double>(steps));
			const double abx = b.x - a.x;
			const double aby = b.y - a.y;
			const double span = abx * abx + aby * aby;
			const double t = span > 0.0 ? std::clamp(((canvasPoint.x - a.x) * abx + (canvasPoint.y - a.y) * aby) / span, 0.0, 1.0) : 0.0;
			const Point2D p{a.x + t * abx, a.y + t * aby};
			const double d = distanceSquared(canvasPoint, p);
			if (d < best) {
				best = d;
				bestSegment = s;
				bestPoint = p;
			}
			a = b;
		}
	}
	PathVertex vertex;
	vertex.location = bestPoint;
	vertex.style = PathStyle::Linear;
	const std::size_t index = bestSegment + 1;
	if (!parameters.setPath(path_, time, path.inserting(vertex, index))) {
		return false;
	}
	// The new vertex takes the rest of the press, so a drag places it.
	selected_ = static_cast<int>(index);
	active_ = Target::Vertex;
	activeIndex_ = static_cast<int>(index);
	return true;
}

bool PathPart::removeSelected(Time time)
{
	OverlayParameters& parameters = control()->parameters();
	PathData path;
	if (selected_ < 0 || !usesPathParameter() || !parameters.getPath(path_, time, path)) {
		return false;
	}
	const std::size_t index = static_cast<std::size_t>(selected_);
	if (index >= path.vertices().size() || path.vertices().size() <= minimumVertexCount) {
		return false;
	}
	selected_ = -1;
	return parameters.setPath(path_, time, path.removing(index));
}

bool PathPart::toggleCorner(Time time, std::size_t index)
{
	PathData path;
	if (!read(time, path) || index >= path.vertices().size()) {
		return false;
	}
	if (!usesPathParameter() && (index >= inTangents.size() || index >= outTangents.size() || inTangents[index] == kParameterIdNone || outTangents[index] == kParameterIdNone)) {
		return false;
	}
	const std::vector<PathVertex>& vertices = path.vertices();
	const std::size_t count = vertices.size();
	const PathVertex before = vertices[index];
	PathVertex after = before;
	const bool corner = before.style != PathStyle::Bezier || (length(before.inTangent) <= kRetracted && length(before.outTangent) <= kRetracted);
	if (corner) {
		const bool closed = path.closed();
		const Point2D previous = closed ? vertices[(index + count - 1) % count].location : (index > 0 ? vertices[index - 1].location : before.location);
		const Point2D next = closed ? vertices[(index + 1) % count].location : (index + 1 < count ? vertices[index + 1].location : before.location);
		const Point2D axis{next.x - previous.x, next.y - previous.y};
		after.style = PathStyle::Bezier;
		if (length(axis) >= 1e-9) {
			after.outTangent = {axis.x / 6.0, axis.y / 6.0};
			after.inTangent = {-axis.x / 6.0, -axis.y / 6.0};
		}
	} else {
		after.style = PathStyle::Linear;
		after.inTangent = {0, 0};
		after.outTangent = {0, 0};
	}
	return writeVertex(time, index, before, after);
}

// ---- drawing ------------------------------------------------------------------------------------

void PathPart::draw(DrawKit& kit, bool, const OverlayGeometry& geometry)
{
	PathData path;
	if (!read(geometry.time, path) || path.empty()) {
		return;
	}
	const std::vector<Point2D> flat = path.flattened(stepsPerSegment);
	if (flat.size() >= 2) {
		kit.setColor(color);
		kit.lineStrip(flat);
	}
	const std::vector<PathVertex>& vertices = path.vertices();
	if (has(PathPartOption::TangentHandles)) {
		for (const PathVertex& vertex : vertices) {
			if (!hasTangents(vertex.style)) {
				continue;
			}
			for (const bool outgoing : {false, true}) {
				if (length(outgoing ? vertex.outTangent : vertex.inTangent) <= kRetracted) {
					continue;
				}
				const Point2D end = tip(vertex, outgoing);
				kit.setColor(color);
				kit.lines({vertex.location, end});
				drawHandle(kit, end, handleRadius, false, geometry);
			}
		}
	}
	if (has(PathPartOption::VertexHandles)) {
		for (std::size_t i = 0; i < vertices.size(); ++i) {
			drawHandle(kit, vertices[i].location, handleRadius, static_cast<int>(i) == selected_, geometry);
		}
	}
}

OFXGRIP_NAMESPACE_END
