// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  OverlayPath.hpp
	@brief An on-screen path part: one part that draws a path and edits its vertices and tangents.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripOSCPathPart`. One part owns the whole
	path and records which vertex, tangent, or segment a gesture touches. It reads and writes the
	path through one of two backings:

	- A path parameter (`OverlayParameters::getPath`): the whole `PathData` is one value, so the
	  vertex count changes at run time and the `Editable` option inserts and deletes vertices.
	- Point parameters: one location parameter per vertex, with optional tangent and weight
	  parameters, at a fixed vertex count. Each field keyframes on its own.

	Tangents are vectors from the vertex location, as in `PathVertex`, so moving a vertex
	carries its tangents. The canvas is canonical and square, so tangent mirroring and snapping
	work in it directly.
*/
#pragma once

#include <ofxgrip/core/Overlay.hpp>
#include <ofxgrip/core/Path.hpp>

#include <cstdint>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The interactions a `PathPart` turns on. Introduced in OfxGrip 0.5.0. */
enum class PathPartOption : std::uint8_t {
	VertexHandles = 1u << 0,   /*!< Draws and drags a handle at each vertex. */
	TangentHandles = 1u << 1,  /*!< Draws and drags the tangents of Bezier and super-ellipse vertices. */
	Editable = 1u << 2,        /*!< A segment click inserts a vertex, a delete click or the Delete key removes one, and a double click toggles corner and smooth. Inserting and removing need the path backing. */
	BodyDrag = 1u << 3,        /*!< A segment drag moves the whole path. */
	/*! Draws a path from nothing. While the path is open, a press away from it adds a corner at its end,
	    and a press on the first of three or more corners closes it. It needs the path backing, and takes
	    every press no other part takes. `kPathPartAll` leaves it out. Introduced in OfxGrip 0.5.0. */
	Drawing = 1u << 4,
};
constexpr std::uint8_t operator|(PathPartOption a, PathPartOption b) noexcept { return static_cast<std::uint8_t>(static_cast<std::uint8_t>(a) | static_cast<std::uint8_t>(b)); }
inline constexpr std::uint8_t kPathPartAll = 0x0F;

/*! A path, drawn and edited in place. Introduced in OfxGrip 0.5.0.
    @discussion A hit prefers a vertex, then a tangent tip, then the stroke. A press selects the
    vertex it hits. Dragging a tangent mirrors the opposite tangent's direction and keeps its
    length. While dragging a tangent:
    - Alt (Option) breaks the mirrored pair.
    - Shift snaps the tangent's angle to 45° and keeps its length.
    - The delete modifier retracts the tangent onto its vertex, making that side straight.

    With `Editable`, a segment press inserts a linear vertex at the nearest point on the curve
    and drags it; a delete click on a vertex or the Delete key removes the selected vertex
    down to `minimumVertexCount`; and a double click on a vertex toggles it between a corner
    (linear, retracted tangents) and a smooth Bezier vertex whose tangents lie along its
    neighbors' axis, each a sixth of that span. */
class PathPart : public OverlayPart {
public:
	/*! A part on a path parameter. */
	PathPart(int partId, ParameterId path, std::uint8_t options = static_cast<std::uint8_t>(PathPartOption::VertexHandles));
	/*! A part on one location parameter per vertex, linear unless tangent parameters are set. */
	PathPart(int partId, std::vector<ParameterId> locations, bool closed, std::uint8_t options = static_cast<std::uint8_t>(PathPartOption::VertexHandles));

	/*! The point backing's incoming and outgoing tangent parameters, one per vertex. */
	std::vector<ParameterId> inTangents;
	std::vector<ParameterId> outTangents;
	/*! The point backing's spline weight parameters, one per vertex. */
	std::vector<ParameterId> splineWeights;
	/*! The point backing's vertex styles. A missing entry is Bezier for a vertex with a tangent
	    parameter and Linear otherwise. A corner toggle writes here. */
	std::vector<PathStyle> styles;

	std::uint8_t options;
	OverlayColor color{outlineColor()};
	double hitRadius{6};        /*!< The stroke's hit distance, in screen pixels. */
	double vertexHitRadius{10}; /*!< A vertex or tangent handle's hit radius, in screen pixels. */
	double handleRadius{4};     /*!< Half a handle's side, in screen pixels. */
	std::size_t minimumVertexCount{2};
	unsigned stepsPerSegment{16};

	bool usesPathParameter() const noexcept { return path_ != kParameterIdNone; }
	/*! The selected vertex, or -1. */
	int selectedVertex() const noexcept { return selected_; }

	/*! The path as the backing holds it at a time. */
	bool read(Time time, PathData& out) const;

	bool hitTest(const Point2D& canvasPoint, const OverlayGeometry& geometry) override;
	bool penDown(const Point2D& canvasPoint, OverlayModifiers modifiers, const OverlayGeometry& geometry) override;
	bool doubleClick(const Point2D& canvasPoint, OverlayModifiers modifiers, const OverlayGeometry& geometry) override;
	bool keyDown(int keySymbol, OverlayModifiers modifiers, const OverlayGeometry& geometry) override;
	bool drag(const Point2D& canvasPoint, const Point2D& canvasDelta, OverlayModifiers modifiers, const OverlayGeometry& geometry) override;
	void draw(DrawKit& kit, bool selected, const OverlayGeometry& geometry) override;
	bool handlesConstrainDrag() const override { return activeIsTangent(); }
	bool handlesFineDrag() const override { return activeIsTangent(); }

private:
	enum class Target : std::uint8_t { None, Vertex, InTangent, OutTangent, Segment, Empty };

	bool has(PathPartOption option) const noexcept { return (options & static_cast<std::uint8_t>(option)) != 0; }
	bool activeIsTangent() const noexcept { return active_ == Target::InTangent || active_ == Target::OutTangent; }
	PathStyle styleAt(std::size_t index) const noexcept;
	bool writeVertex(Time time, std::size_t index, const PathVertex& before, const PathVertex& after);
	bool translate(Time time, const Point2D& delta);
	bool dragTangent(Time time, std::size_t index, bool outgoing, const Point2D& canvasPoint, OverlayModifiers modifiers);
	bool insertAt(Time time, const Point2D& canvasPoint);
	bool appendAt(Time time, const Point2D& canvasPoint);
	bool closeAt(Time time);
	bool removeSelected(Time time);
	bool toggleCorner(Time time, std::size_t index);

	ParameterId path_{kParameterIdNone};
	std::vector<ParameterId> locations_;
	bool closed_{false};
	int selected_{-1};
	Target hit_{Target::None};
	int hitIndex_{-1};
	Target active_{Target::None};
	int activeIndex_{-1};
};

OFXGRIP_NAMESPACE_END
