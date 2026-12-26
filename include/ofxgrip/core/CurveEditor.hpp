// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  CurveEditor.hpp
	@brief An editor for one curve: a strip that draws the curve and moves its points.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripCurveEditorView` as a `ViewContent`. It
	draws the curve with the builders a render uses, so the drawn curve is the applied curve.

	- A click on a point selects it, and a drag moves it. A click elsewhere adds a point there.
	- Alt (Option) slows a drag to `slowDragScale` of the mouse's travel. Shift holds a drag to the
	  axis that moved farther.
	- The delete modifier's click (Command on macOS, Control elsewhere), the Delete key, a drag far
	  outside the strip, and the contextual menu each remove a point.
	- A double click resets the curve to its role's neutral shape.
	- The first and last point of a linear curve keep their x and are never removed. A circular
	  curve keeps its last remaining point.
*/
#pragma once

#include <ofxgrip/core/Curve.hpp>
#include <ofxgrip/core/ViewContent.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! What the strip shows behind the curve. Introduced in OfxGrip 0.5.0. */
enum class CurveBackground : std::uint8_t {
	Grid = 0,
	HueSpectrum,
	LumaRamp,
	SaturationRamp,
	RedRamp,
	GreenRamp,
	BlueRamp,
	AlphaChecker,
};

/*! One stop of a vertical background gradient. Introduced in OfxGrip 0.5.0. */
struct CurvePaint {
	enum class Kind : std::uint8_t {
		None = 0,  /*!< Fades to the strip's base tone. */
		Color,
		Hue,       /*!< The hue spectrum along x. */
	};
	Kind kind{Kind::None};
	OverlayColor color;
	bool operator==(const CurvePaint&) const = default;
};

/*! How the editor shows a point's value. Introduced in OfxGrip 0.5.0. */
enum class CurveReadout : std::uint8_t {
	None = 0,
	FloatingChip,   /*!< Beside the point. */
	Axis,           /*!< Guides to both axes, with a value on each. */
	Corner,         /*!< In the strip's upper-left corner. */
	SystemTooltip,  /*!< Through `toolTip`. */
};

/*! The units of a readout. Introduced in OfxGrip 0.5.0. */
enum class CurveReadoutUnits : std::uint8_t {
	Normalized = 0,  /*!< 0.00 to 1.00. */
	EightBit,        /*!< 0 to 255. */
	Percent,
	DomainAware,     /*!< A circular x in degrees, and 0 to 255 otherwise. */
};

/*! Which point the readout describes. The selected point comes first in every case. Introduced in
    OfxGrip 0.5.0. */
enum class CurveReadoutTrigger : std::uint8_t {
	ActivePoint = 0,         /*!< The selected point only. */
	ActiveAndHover,          /*!< Also the point under the mouse. */
	ActiveAndModifierHover,  /*!< Also the point under the mouse while the delete modifier is down. */
};

/*! The look of an editor. Introduced in OfxGrip 0.5.0. */
struct CurveEditorStyle {
	CurveBackground background{CurveBackground::Grid};
	/*! Equal parts the grid splits each axis into. Lines past the quarters are dimmer. */
	int gridDivisions{8};
	OverlayColor lineColor;
	/*! Draws the line in the hue at each x, in place of `lineColor`. */
	bool hueLine{false};
	/*! In points, held to 0.1 through 8. */
	double lineWidth{1};
	/*! A vertical gradient from the bottom through the center to the top. Any stop replaces
	    `background`. */
	std::optional<CurvePaint> top;
	std::optional<CurvePaint> center;
	std::optional<CurvePaint> bottom;
	CurveReadout readout{CurveReadout::None};
	CurveReadoutUnits readoutUnits{CurveReadoutUnits::Normalized};
	CurveReadoutTrigger readoutTrigger{CurveReadoutTrigger::ActivePoint};
	bool operator==(const CurveEditorStyle&) const = default;
};

/*! The editor. Introduced in OfxGrip 0.5.0. */
class CurveEditor final : public ViewContent {
public:
	/*! Starts with the role's neutral curve. */
	explicit CurveEditor(CurveRole role = CurveRole::Remap, CurveDomain domain = CurveDomain::Linear, CurveEditorStyle style = {});

	const CurveData& curve() const noexcept { return curve_; }
	/*! Shows a curve without reporting an edit. The selection follows its point, and goes when the
	    curve lacks the point. The curve takes the editor's role and domain. */
	void setCurve(const CurveData& curve);
	/*! Puts back the role's neutral curve and commits. */
	void reset();

	const CurveEditorStyle& style() const noexcept { return style_; }
	void setStyle(const CurveEditorStyle& style);
	/*! The fraction of the mouse's travel a slowed drag applies, held to 0.01 through 1. */
	double slowDragScale() const noexcept { return slowDragScale_; }
	void setSlowDragScale(double scale) noexcept;
	std::optional<std::size_t> selectedPoint() const noexcept { return selected_; }

	/*! Runs on every step of a drag, for live feedback. */
	std::function<void(const CurveData&)> onEdit;
	/*! Runs when an edit ends: one undo step. */
	std::function<void(const CurveData&)> onCommit;
	/*! The modifier convention the editor reads. */
	bool macConvention{kOverlayMacConvention};

	/*! The part of the view the curve spans. */
	RectD curveBounds() const noexcept;
	Point2D viewPoint(const Point2D& curvePoint) const noexcept;
	/*! The curve's coordinates at a view position. Both axes clamp to 0 through 1, and a circular x
	    folds. */
	Point2D curvePoint(const Point2D& viewPoint) const noexcept;
	/*! The point the readout describes. */
	std::optional<std::size_t> readoutPoint() const noexcept { return selected_ ? selected_ : hovered_; }
	/*! The text of the readout at a curve position. */
	std::string readoutText(const Point2D& curvePoint) const;

	void draw(DrawKit& kit) override;
	void mouseDown(const ViewMouse& mouse) override;
	void mouseDragged(const ViewMouse& mouse) override;
	void mouseUp(const ViewMouse& mouse) override;
	void mouseMoved(const ViewMouse& mouse) override;
	void mouseExited() override;
	bool keyDown(int keySymbol, OverlayModifiers modifiers) override;
	std::vector<ViewMenuItem> menu(const Point2D& position) override;
	std::string toolTip() const override;

private:
	std::optional<std::size_t> pointAt(const Point2D& position) const noexcept;
	bool removable(std::optional<std::size_t> index) const noexcept;
	void remove(std::size_t index, bool commit);
	void apply(const std::vector<Point2D>& points, std::optional<Point2D> tracked, bool commit);
	void notify(bool commit) const;
	void hover(std::optional<std::size_t> index);
	std::string component(double value, bool isX) const;
	void drawBackground(DrawKit& kit, const RectD& bounds) const;
	void drawGrid(DrawKit& kit, const RectD& bounds) const;
	void drawCurve(DrawKit& kit, const RectD& bounds) const;
	void drawPoints(DrawKit& kit) const;
	void drawReadout(DrawKit& kit, const RectD& bounds) const;

	CurveRole role_;
	CurveDomain domain_;
	CurveEditorStyle style_;
	CurveData curve_;
	double slowDragScale_{0.1};
	std::optional<std::size_t> selected_;
	std::optional<std::size_t> hovered_;
	bool dragging_{false};
	CurveData atPress_;
	/*! Where the dragged point is taken to be. A slowed drag moves it less than the mouse. */
	Point2D dragPosition_;
	Point2D lastMouse_;
	/*! The point's curve position at the press, which Shift holds an axis to. */
	Point2D dragStart_;
};

OFXGRIP_NAMESPACE_END
