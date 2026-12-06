// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  OverlayPoint.hpp
	@brief The options a point parameter's declaration gives its on-screen control, and the parts
	       that honor them.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripPointOptions` and `FxGripPointOSC`. A
	point parameter's `meta` map carries the options under FxGrip's keys, so one declaration
	configures the control in both frameworks. Positions in the options are fractions of the
	input image (0 to 1 across its width and height), as in FxGrip. Distances on screen
	(`pinDistance`, `controlSize`) are screen pixels.
*/
#pragma once

#include <ofxgrip/core/Overlay.hpp>
#include <ofxgrip/core/Value.hpp>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! How a point's value maps onto the frame. The control reads canonical values either way;
    the mapping is carried for the effect. */
enum class PointCoordinateMapping : std::uint8_t {
	Pixel = 0,           /*!< Pixel-based values. */
	QuartzComposer = 1,  /*!< Quartz Composer coordinates. */
};

/*! The direction a point's control moves. */
enum class PointConstraint : std::uint8_t {
	AnyDirection = 0,  /*!< Free movement. */
	Horizontal = 1,    /*!< Locked to the horizontal axis. */
	Vertical = 2,      /*!< Locked to the vertical axis. */
	Distance = 3,      /*!< Kept within `maxDistance` of the distance location. */
};

/*! The divider an axis-constrained point draws. */
enum class PointDivider : std::uint8_t {
	None = 0,                 /*!< No divider. */
	ThinWithControl = 1,      /*!< A thin line through the point, with the handle. */
	ThickWithoutControl = 2,  /*!< A thick band that is the control itself, without the handle. */
};

/*! The option keys, as FxGrip names them. Every key is optional. */
inline constexpr std::string_view kPointKeyRangeMinX = "rangeMinX";
inline constexpr std::string_view kPointKeyRangeMaxX = "rangeMaxX";
inline constexpr std::string_view kPointKeyRangeMinY = "rangeMinY";
inline constexpr std::string_view kPointKeyRangeMaxY = "rangeMaxY";
inline constexpr std::string_view kPointKeyCoordinateMapping = "coordinateMapping";
inline constexpr std::string_view kPointKeyCompensateFrameMargin = "compensateFrameMargin";
inline constexpr std::string_view kPointKeyControlSize = "controlSize";
inline constexpr std::string_view kPointKeyControlColor = "controlColor";
inline constexpr std::string_view kPointKeyPinDistance = "pinDistance";
inline constexpr std::string_view kPointKeyPinAngle = "pinAngle";
inline constexpr std::string_view kPointKeyDisplayName = "displayName";
inline constexpr std::string_view kPointKeyNameOnlyWhenAbove = "nameOnlyWhenAbove";
inline constexpr std::string_view kPointKeyMouseSpeed = "mouseSpeed";
inline constexpr std::string_view kPointKeyMouseSpeedShiftOnly = "mouseSpeedShiftOnly";
inline constexpr std::string_view kPointKeyBackgroundImage = "backgroundImage";
inline constexpr std::string_view kPointKeyBackgroundImageSize = "backgroundImageSize";
inline constexpr std::string_view kPointKeyBackgroundImageX = "backgroundImageX";
inline constexpr std::string_view kPointKeyBackgroundImageY = "backgroundImageY";
inline constexpr std::string_view kPointKeyConstraint = "constraint";
inline constexpr std::string_view kPointKeyDivider = "divider";
inline constexpr std::string_view kPointKeyDistanceFromX = "distanceFromX";
inline constexpr std::string_view kPointKeyDistanceFromY = "distanceFromY";
inline constexpr std::string_view kPointKeyMaxDistance = "maxDistance";
inline constexpr std::string_view kPointKeyDistanceShiftOneAxis = "distanceShiftOneAxis";

/*! A point parameter's control options. Introduced in OfxGrip 0.5.0.
    @discussion The defaults are FxGrip's. `fromMeta` reads each key once. A missing key, or
    one of the wrong kind, takes the default. */
struct PointOptions {
	double rangeMinX{0};  /*!< The range the written position clamps to, as image fractions. */
	double rangeMaxX{1};
	double rangeMinY{0};
	double rangeMaxY{1};
	PointCoordinateMapping coordinateMapping{PointCoordinateMapping::Pixel};
	bool compensateFrameMargin{false};
	double controlSize{0};                    /*!< The handle's side in screen pixels; 0 keeps the part's own size. */
	std::optional<OverlayColor> controlColor; /*!< The handle's colour; none draws the standard handle. */
	double pinDistance{0};                    /*!< Screen pixels from the point to a pin handle; 0 draws no pin. */
	double pinAngle{0};                       /*!< Degrees, 0 to the right, counterclockwise. */
	bool displayName{false};
	bool nameOnlyWhenAbove{true};
	double mouseSpeed{1};                     /*!< The drag's travel multiplier; a value that is not positive reads as 1. */
	bool mouseSpeedShiftOnly{false};
	std::string backgroundImage;
	double backgroundImageSize{1};
	double backgroundImageX{0.5};
	double backgroundImageY{0.5};
	PointConstraint constraint{PointConstraint::AnyDirection};
	PointDivider divider{PointDivider::None};
	double distanceFromX{0.5};
	double distanceFromY{0.5};
	double maxDistance{1};                    /*!< A fraction of the image width. */
	bool distanceShiftOneAxis{false};

	bool displayAsPin() const noexcept { return pinDistance != 0.0; }
	bool axisConstrained() const noexcept { return constraint == PointConstraint::Horizontal || constraint == PointConstraint::Vertical; }

	/*! Reads the options from a parameter's `meta` map. A colour is an RGB, RGBA, or 3D point
	    value; an RGB colour is opaque. */
	static PointOptions fromMeta(const std::map<std::string, Value>& meta);

	/*! Applies the constraint and the range to a drag's target. `anchor` is the value when the
	    drag began. Positions are canonical; `image` maps the fractions. */
	Point2D constrain(const Point2D& anchor, const Point2D& target, bool shift, const RectD& image) const noexcept;
};

/*! A point handle that honors `PointOptions`. Introduced in OfxGrip 0.5.0.
    @discussion The handle draws at the value, or as a pin `pinDistance` screen pixels away
    along `pinAngle` with a stem back to the value. A drag moves the value by the pointer's
    travel times `mouseSpeed` (only while Shift is held when `mouseSpeedShiftOnly` is set), so
    the value never jumps to the pointer. The constraint and range apply to every write. The
    part reads Shift itself when `mouseSpeedShiftOnly` or `distanceShiftOneAxis` needs it, and
    the control's axis constraint applies otherwise. */
class RichPointHandlePart : public PointHandlePart {
public:
	RichPointHandlePart(int partId, ParameterId parameter, PointOptions options) : PointHandlePart(partId, parameter), options_(std::move(options)) {}
	const PointOptions& options() const noexcept { return options_; }
	/*! Half the handle's side in screen pixels. */
	double effectiveHandleRadius() const noexcept { return options_.controlSize > 0.0 ? options_.controlSize / 2.0 : handleRadius; }
	/*! The handle's canvas position: the value plus the pin offset. */
	bool handlePoint(const OverlayGeometry& geometry, Point2D& out) const;

	bool hitTest(const Point2D& canvasPoint, const OverlayGeometry& geometry) override;
	bool penDown(const Point2D& canvasPoint, OverlayModifiers modifiers, const OverlayGeometry& geometry) override;
	bool drag(const Point2D& canvasPoint, const Point2D& canvasDelta, OverlayModifiers modifiers, const OverlayGeometry& geometry) override;
	void draw(DrawKit& kit, bool selected, const OverlayGeometry& geometry) override;
	bool handlesConstrainDrag() const override;

protected:
	Point2D pinOffset(const OverlayGeometry& geometry) const noexcept;

private:
	PointOptions options_;
	Point2D anchor_;
	Point2D virtual_;
	bool dragging_{false};
};

/*! The divider of an axis-constrained point: a line across the image through the point,
    perpendicular to the axis it moves along. A thin divider draws only. A thick divider is the
    control: it answers hits along its length and drags the point. Introduced in OfxGrip 0.5.0. */
class PointDividerPart : public RichPointHandlePart {
public:
	PointDividerPart(int partId, ParameterId parameter, PointOptions options, bool draggable)
	: RichPointHandlePart(partId, parameter, std::move(options)), draggable_(draggable)
	{
	}
	bool draggable() const noexcept { return draggable_; }
	double lineHitRadius{6};  /*!< Screen pixels. */
	bool hitTest(const Point2D& canvasPoint, const OverlayGeometry& geometry) override;
	void draw(DrawKit& kit, bool selected, const OverlayGeometry& geometry) override;

private:
	bool draggable_;
};

/*! The parameter name beside a point's handle. With `nameOnlyWhenAbove` it draws only while
    the handle it tracks is hovered or dragged. Introduced in OfxGrip 0.5.0. */
class PointLabelPart : public HudPart {
public:
	PointLabelPart(int partId, std::string text) : HudPart(partId, std::move(text)) {}
	int handlePartId{0};
	bool nameOnlyWhenAbove{true};
	bool visible() const noexcept;
	void draw(DrawKit& kit, bool selected, const OverlayGeometry& geometry) override;
};

/*! The parts for one point, numbered from `firstPartId`: the divider (an axis constraint with a
    divider), the handle (omitted for the thick divider, which is the control), and the name
    label (`displayName` with a name). Introduced in OfxGrip 0.5.0.
    @discussion The background image is not drawn: the draw suite has no image primitive. */
std::vector<std::unique_ptr<OverlayPart>> pointParts(const PointOptions& options, int firstPartId, ParameterId parameter, const std::string& name);

/*! Adds a point's parts to a control, numbered after its highest part. Introduced in OfxGrip
    0.5.0. */
void addPointParts(OverlayControl& control, ParameterId parameter, const std::string& name, const PointOptions& options);

OFXGRIP_NAMESPACE_END
