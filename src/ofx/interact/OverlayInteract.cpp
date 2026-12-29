// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/interact/OverlayInteract.hpp>

#include <ofxgrip/ofx/interact/GlFunctions.hpp>
#include <ofxgrip/ofx/interact/PointerButtons.hpp>

#include "ofxDrawSuite.h"
#include "ofxInteract.h"
#include "ofxKeySyms.h"

#include <algorithm>
#include <cmath>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr double kPi = 3.14159265358979323846;

Point2D readPoint(const PropertySet& in, const char* name, Point2D fallback)
{
	const std::vector<double> v = in.getDoubles(name);
	return v.size() == 2 ? Point2D{v[0], v[1]} : fallback;
}

/*! A kit that scales every point by a factor and forwards the call. The factor maps the
    effect's canonical units to the host's (Q-RESOLVE-041). */
class ScaledDrawKit final : public DrawKit {
public:
	ScaledDrawKit(DrawKit& inner, double factor) : inner_(inner), factor_(factor) {}
	OverlayColor standardColor(OverlayColorRole role) override { return inner_.standardColor(role); }
	void setColor(const OverlayColor& color) override { inner_.setColor(color); }
	void setLineWidth(float width) override { inner_.setLineWidth(width); }
	void setStipple(OverlayStipple pattern) override { inner_.setStipple(pattern); }
	void lines(const std::vector<Point2D>& points) override { inner_.lines(scaled(points)); }
	void lineStrip(const std::vector<Point2D>& points) override { inner_.lineStrip(scaled(points)); }
	void lineLoop(const std::vector<Point2D>& points) override { inner_.lineLoop(scaled(points)); }
	void rectangle(const Point2D& a, const Point2D& b) override { inner_.rectangle(scaled(a), scaled(b)); }
	void polygon(const std::vector<Point2D>& points) override { inner_.polygon(scaled(points)); }
	void ellipse(const Point2D& a, const Point2D& b) override { inner_.ellipse(scaled(a), scaled(b)); }
	void text(const std::string& utf8, const Point2D& position, OverlayTextAlign align) override { inner_.text(utf8, scaled(position), align); }

private:
	Point2D scaled(const Point2D& p) const noexcept { return {p.x * factor_, p.y * factor_}; }
	std::vector<Point2D> scaled(const std::vector<Point2D>& points) const
	{
		std::vector<Point2D> out;
		out.reserve(points.size());
		for (const Point2D& p : points) {
			out.push_back(scaled(p));
		}
		return out;
	}
	DrawKit& inner_;
	double factor_;
};

}  // namespace

InteractArgs readInteractArgs(const PropertySet& in)
{
	InteractArgs a;
	a.time = in.getDouble(kOfxPropTime, 0.0, 0);
	const std::vector<double> scale = in.getDoubles(kOfxImageEffectPropRenderScale);
	if (scale.size() == 2 && scale[0] > 0.0 && scale[1] > 0.0) {
		a.renderScale = {scale[0], scale[1]};
	}
	const Point2D pixelScale = readPoint(in, kOfxInteractPropPixelScale, {1, 1});
	// A scale of 0 reads as 1: hosts that report nothing must not shrink every handle to nothing.
	a.pixelScale = {pixelScale.x > 0.0 ? pixelScale.x : 1.0, pixelScale.y > 0.0 ? pixelScale.y : 1.0};
	a.penPosition = readPoint(in, kOfxInteractPropPenPosition, {});
	a.penViewportPosition = readPoint(in, kOfxInteractPropPenViewportPosition, {});
	// Q-NATRON-013: a pen-up can carry a timestamp-like pressure. Anything outside 0...1 reads as 1.
	const double pressure = in.getDouble(kOfxInteractPropPenPressure, 1.0, 0);
	a.penPressure = std::isfinite(pressure) && pressure >= 0.0 && pressure <= 1.0 ? pressure : 1.0;
	const std::vector<double> background = in.getDoubles(kOfxInteractPropBackgroundColour);
	if (background.size() >= 3) {
		a.background = {static_cast<float>(background[0]), static_cast<float>(background[1]), static_cast<float>(background[2]), 1.0f};
	}
	// Q-OFX-ANY-012 and Q-NATRON-003: the ratio is used only when present and at least 1.
	a.screenPixelRatio = std::max(1.0, in.getDouble(kInteractPropScreenPixelRatio, 1.0, 0));
	a.keySymbol = in.getInt(kOfxPropKeySym, 0, 0);
	a.keyString = in.getString(kOfxPropKeyString, std::string(), 0);
	a.drawContext = in.getPointer(kOfxInteractPropDrawContext).value_or(nullptr);
	return a;
}

bool interactModifierForKey(int keySymbol, bool macMapping, OverlayModifier& out) noexcept
{
	switch (keySymbol) {
	case kOfxKey_Shift_L:
	case kOfxKey_Shift_R:
		out = OverlayModifier::Shift;
		return true;
	case kOfxKey_Control_L:
	case kOfxKey_Control_R:
		// Q-OFX-ANY-005: on macOS the Command key arrives as Control and Control as Meta.
		out = macMapping ? OverlayModifier::Command : OverlayModifier::Control;
		return true;
	case kOfxKey_Alt_L:
	case kOfxKey_Alt_R:
		out = OverlayModifier::Alt;
		return true;
	case kOfxKey_Meta_L:
	case kOfxKey_Meta_R:
	case kOfxKey_Super_L:
	case kOfxKey_Super_R:
		out = macMapping ? OverlayModifier::Control : OverlayModifier::Command;
		return true;
	default:
		return false;
	}
}

// ---- draw suite kit -----------------------------------------------------------------------------

OverlayColor DrawSuiteKit::standardColor(OverlayColorRole role)
{
	OfxRGBAColourF colour{1, 1, 1, 1};
	if (suite_ != nullptr && suite_->getColour != nullptr && context_ != nullptr) {
		if (suite_->getColour(static_cast<OfxDrawContextHandle>(context_), static_cast<OfxStandardColour>(role), &colour) == kOfxStatOK) {
			return {colour.r, colour.g, colour.b, colour.a};
		}
	}
	return RecordingDrawKit().standardColor(role);
}

void DrawSuiteKit::setColor(const OverlayColor& color)
{
	if (suite_ == nullptr || suite_->setColour == nullptr || context_ == nullptr) {
		return;
	}
	const OfxRGBAColourF colour{color.r, color.g, color.b, color.a};
	suite_->setColour(static_cast<OfxDrawContextHandle>(context_), &colour);
}

void DrawSuiteKit::setLineWidth(float width)
{
	lineWidth_ = width;
	if (suite_ != nullptr && suite_->setLineWidth != nullptr && context_ != nullptr) {
		suite_->setLineWidth(static_cast<OfxDrawContextHandle>(context_), width);
	}
}

void DrawSuiteKit::setStipple(OverlayStipple pattern)
{
	stipple_ = pattern;
	if (suite_ != nullptr && suite_->setLineStipple != nullptr && context_ != nullptr) {
		suite_->setLineStipple(static_cast<OfxDrawContextHandle>(context_), static_cast<OfxDrawLineStipplePattern>(pattern));
	}
}

void DrawSuiteKit::draw(int primitive, const std::vector<Point2D>& points)
{
	if (suite_ == nullptr || suite_->draw == nullptr || context_ == nullptr || points.empty()) {
		return;
	}
	std::vector<OfxPointD> native;
	native.reserve(points.size());
	for (const Point2D& p : points) {
		native.push_back(OfxPointD{p.x, p.y});
	}
	suite_->draw(static_cast<OfxDrawContextHandle>(context_), static_cast<OfxDrawPrimitive>(primitive), native.data(), static_cast<int>(native.size()));
}

void DrawSuiteKit::lines(const std::vector<Point2D>& points)
{
	draw(kOfxDrawPrimitiveLines, points);
}

void DrawSuiteKit::lineStrip(const std::vector<Point2D>& points)
{
	draw(kOfxDrawPrimitiveLineStrip, points);
}

void DrawSuiteKit::lineLoop(const std::vector<Point2D>& points)
{
	draw(kOfxDrawPrimitiveLineLoop, points);
}

void DrawSuiteKit::rectangle(const Point2D& a, const Point2D& b)
{
	if (lineStep_ > 0) {
		fillLines({a, {b.x, a.y}, b, {a.x, b.y}});
		return;
	}
	draw(kOfxDrawPrimitiveRectangle, {a, b});
}

void DrawSuiteKit::polygon(const std::vector<Point2D>& points)
{
	if (lineStep_ > 0) {
		fillLines(points);
		return;
	}
	draw(kOfxDrawPrimitivePolygon, points);
}

void DrawSuiteKit::fillLines(const std::vector<Point2D>& outline)
{
	if (outline.size() < 3) {
		return;
	}
	const auto [lowest, highest] = std::minmax_element(outline.begin(), outline.end(), [](const Point2D& a, const Point2D& b) { return a.y < b.y; });
	const double bottom = lowest->y;
	const double top = highest->y;
	if (!std::isfinite(bottom) || !std::isfinite(top)) {
		return;
	}
	// The lines of all shapes lie on one grid, so shapes side by side leave no gap and no overlap. No
	// screen has more rows than the limit, so a taller shape reaches far past the viewer.
	constexpr double kMostLines = 16384;
	const double step = std::max(lineStep_, (top - bottom) / kMostLines);
	std::vector<Point2D> segments;
	const auto addRow = [&](double y) {
		std::vector<double> crossings;
		for (std::size_t i = 0; i < outline.size(); ++i) {
			const Point2D& a = outline[i];
			const Point2D& b = outline[(i + 1) % outline.size()];
			if ((a.y > y) != (b.y > y)) {
				crossings.push_back(a.x + (y - a.y) / (b.y - a.y) * (b.x - a.x));
			}
		}
		std::sort(crossings.begin(), crossings.end());
		for (std::size_t i = 0; i + 1 < crossings.size(); i += 2) {
			segments.push_back({crossings[i], y});
			segments.push_back({crossings[i + 1], y});
		}
	};
	const double first = std::ceil(bottom / step - 0.5);
	for (double row = first; (row + 0.5) * step < top; ++row) {
		addRow((row + 0.5) * step);
	}
	// A shape between two rows still shows.
	if (segments.empty()) {
		addRow((bottom + top) / 2);
	}
	const float width = lineWidth_;
	const OverlayStipple stipple = stipple_;
	setLineWidth(1);
	setStipple(OverlayStipple::Solid);
	draw(kOfxDrawPrimitiveLines, segments);
	setLineWidth(width);
	setStipple(stipple);
}

void DrawSuiteKit::ellipse(const Point2D& a, const Point2D& b)
{
	draw(kOfxDrawPrimitiveEllipse, {a, b});
}

void DrawSuiteKit::text(const std::string& utf8, const Point2D& position, OverlayTextAlign align)
{
	if (suite_ == nullptr || suite_->drawText == nullptr || context_ == nullptr) {
		return;
	}
	int flags = 0;
	switch (align) {
	case OverlayTextAlign::LeftBottom: flags = kOfxDrawTextAlignmentLeft | kOfxDrawTextAlignmentBottom; break;
	case OverlayTextAlign::CenterBottom: flags = kOfxDrawTextAlignmentCenterH | kOfxDrawTextAlignmentBottom; break;
	case OverlayTextAlign::RightBottom: flags = kOfxDrawTextAlignmentRight | kOfxDrawTextAlignmentBottom; break;
	case OverlayTextAlign::LeftTop: flags = kOfxDrawTextAlignmentLeft | kOfxDrawTextAlignmentTop; break;
	case OverlayTextAlign::CenterTop: flags = kOfxDrawTextAlignmentCenterH | kOfxDrawTextAlignmentTop; break;
	case OverlayTextAlign::RightTop: flags = kOfxDrawTextAlignmentRight | kOfxDrawTextAlignmentTop; break;
	case OverlayTextAlign::Center: flags = kOfxDrawTextAlignmentCenterH | kOfxDrawTextAlignmentCenterV; break;
	}
	const OfxPointD at{position.x, position.y};
	suite_->drawText(static_cast<OfxDrawContextHandle>(context_), utf8.c_str(), &at, flags);
}

// ---- OpenGL kit ---------------------------------------------------------------------------------

bool GlDrawKit::available() noexcept
{
	return GlFunctions::system() != nullptr;
}

GlDrawKit::GlDrawKit() : GlDrawKit(GlFunctions::system()) {}

GlDrawKit::GlDrawKit(const GlFunctions* functions) : gl_(functions)
{
	active_ = gl_ != nullptr && gl_->complete() && gl_->hasCurrentContext();
}

OverlayColor GlDrawKit::standardColor(OverlayColorRole role)
{
	return RecordingDrawKit().standardColor(role);
}

void GlDrawKit::emit(unsigned mode, const std::vector<Point2D>& points)
{
	if (!active_) {
		return;
	}
	gl_->begin(mode);
	for (const Point2D& p : points) {
		gl_->vertex2d(p.x, p.y);
	}
	gl_->end();
}

void GlDrawKit::setColor(const OverlayColor& color)
{
	if (!active_) {
		return;
	}
	gl_->color4f(color.r, color.g, color.b, color.a);
}

void GlDrawKit::setLineWidth(float width)
{
	if (!active_) {
		return;
	}
	gl_->lineWidth(width <= 0.0f ? 1.0f : width);
}

void GlDrawKit::setStipple(OverlayStipple pattern)
{
	if (!active_) {
		return;
	}
	if (pattern == OverlayStipple::Solid) {
		gl_->disable(gl::kLineStipple);
		return;
	}
	unsigned short bits = 0xFFFF;
	switch (pattern) {
	case OverlayStipple::Dot: bits = 0xAAAA; break;
	case OverlayStipple::Dash: bits = 0xF0F0; break;
	case OverlayStipple::AltDash: bits = 0x0F0F; break;
	case OverlayStipple::DotDash: bits = 0xE4E4; break;
	case OverlayStipple::Solid: break;
	}
	gl_->enable(gl::kLineStipple);
	gl_->lineStipple(1, bits);
}

void GlDrawKit::lines(const std::vector<Point2D>& points)
{
	emit(gl::kLines, points);
}

void GlDrawKit::lineStrip(const std::vector<Point2D>& points)
{
	emit(gl::kLineStrip, points);
}

void GlDrawKit::lineLoop(const std::vector<Point2D>& points)
{
	emit(gl::kLineLoop, points);
}

void GlDrawKit::rectangle(const Point2D& a, const Point2D& b)
{
	emit(gl::kQuads, {a, {b.x, a.y}, b, {a.x, b.y}});
}

void GlDrawKit::polygon(const std::vector<Point2D>& points)
{
	emit(gl::kPolygon, points);
}

void GlDrawKit::ellipse(const Point2D& a, const Point2D& b)
{
	if (!active_) {
		return;
	}
	std::vector<Point2D> rim;
	const Point2D center{(a.x + b.x) / 2.0, (a.y + b.y) / 2.0};
	const double rx = std::abs(b.x - a.x) / 2.0;
	const double ry = std::abs(b.y - a.y) / 2.0;
	for (int i = 0; i < 48; ++i) {
		const double t = static_cast<double>(i) * 2.0 * kPi / 48.0;
		rim.push_back({center.x + std::cos(t) * rx, center.y + std::sin(t) * ry});
	}
	emit(gl::kLineLoop, rim);
}

void GlDrawKit::text(const std::string&, const Point2D&, OverlayTextAlign)
{
	// Fixed-function OpenGL draws no text; the draw suite does.
}

void GlDrawKit::finish()
{
	if (!active_) {
		return;
	}
	// Q-NUKE-011: the host expects the modelview matrix mode current when drawing ends.
	gl_->disable(gl::kLineStipple);
	gl_->matrixMode(gl::kModelView);
}

// ---- the live overlay ---------------------------------------------------------------------------

OverlayInteract::OverlayInteract(std::unique_ptr<OverlayOwner> owner, void* handle) : owner_(std::move(owner)), host_(owner_->host()), effectLife_(host_.lifetime()), control_(owner_->createOverlay()), handle_(handle) {}

OverlayInteract::~OverlayInteract()
{
	closeEdit();
}

OverlayGeometry OverlayInteract::geometryFor(const InteractArgs& args)
{
	OverlayGeometry g;
	g.time = args.time;
	g.pixelScale = args.pixelScale;
	g.screenPixelRatio = args.screenPixelRatio;
	const Point2D size = host_.time().projectSize();
	const Point2D offset = host_.time().projectOffset();
	g.imageBounds = {offset.x, offset.y, offset.x + size.x, offset.y + size.y};
	// The source clip's region of definition is the image the control draws over.
	if (OfxImageClipHandle source = host_.clipHandle(kOfxImageEffectSimpleSourceClipName)) {
		OfxRectD rod{};
		if (host_.suites().imageEffect->clipGetRegionOfDefinition != nullptr && host_.suites().imageEffect->clipGetRegionOfDefinition(source, args.time, &rod) == kOfxStatOK && rod.x2 > rod.x1 && rod.y2 > rod.y1) {
			const double k = canonicalScale_;
			g.imageBounds = {rod.x1 * k, rod.y1 * k, rod.x2 * k, rod.y2 * k};
		}
	}
	geometry_ = g;
	return g;
}

void OverlayInteract::applyModifier(int keySymbol, bool down)
{
	OverlayModifier modifier{};
	if (interactModifierForKey(keySymbol, host_.profile().has(Quirk::MacModifierKeyMapping), modifier)) {
		modifiers_.set(modifier, down);
	}
}

OfxStatus OverlayInteract::dispatch(Action action, const PropertySet& in, const PropertySet&)
{
	if (effectLife_.expired()) {
		return kOfxStatReplyDefault;
	}
	const HostInstance::PhaseScope scope(Phase::Interact);
	InteractArgs args = readInteractArgs(in);
	// Q-RESOLVE-041: the control works in the effect's canonical units. Resolve states the
	// pixel scale in full-size units at every playback resolution, so it needs no conversion.
	const double k = host_.canonicalScale();
	canonicalScale_ = k;
	args.renderScale = {args.renderScale.x / k, args.renderScale.y / k};
	args.penPosition = {args.penPosition.x * k, args.penPosition.y * k};
	switch (action) {
	case Action::InteractDraw:
		return draw(args);
	case Action::InteractPenDown:
	case Action::InteractPenMotion:
	case Action::InteractPenUp:
		return pen(action, args);
	case Action::InteractKeyDown:
	case Action::InteractKeyUp:
	case Action::InteractKeyRepeat:
		return key(action, args);
	case Action::InteractGainFocus:
		return kOfxStatOK;
	case Action::InteractLoseFocus:
		modifiers_ = {};
		if (control_->dragging()) {
			changedInDrag_ = control_->penUp(lastPen_, modifiers_, geometry_) || changedInDrag_;
			endEdit();
		}
		closeEdit();
		return kOfxStatOK;
	default:
		return kOfxStatReplyDefault;
	}
}

OfxStatus OverlayInteract::draw(const InteractArgs& args)
{
	const OverlayGeometry geometry = geometryFor(args);
	++draws_;
	const Suites& suites = host_.suites();
	if (args.drawContext != nullptr && suites.draw != nullptr) {
		DrawSuiteKit kit(suites.draw, args.drawContext);
		if (host_.profile().has(Quirk::OutlinesInsteadOfFills)) {
			kit.fillWithLines(geometry.pixelScale.y / canonicalScale_);
		}
		ScaledDrawKit scaled(kit, 1.0 / canonicalScale_);
		control_->draw(scaled, geometry);
		return kOfxStatOK;
	}
	GlDrawKit kit;
	ScaledDrawKit scaled(kit, 1.0 / canonicalScale_);
	control_->draw(scaled, geometry);
	kit.finish();
	return kOfxStatOK;
}

OfxStatus OverlayInteract::pen(Action action, const InteractArgs& args)
{
	const OverlayGeometry geometry = geometryFor(args);
	lastPen_ = args.penPosition;
	bool changed = false;
	bool handled = false;
	switch (action) {
	case Action::InteractPenDown:
		// Q-NATRON-013: a right-click arrives as a plain pen-down, and the host's menu then takes
		// the pen-up. The host keeps the right button to itself.
		if (host_.profile().has(Quirk::PenButtonUnreported) && secondaryPointerButtonDown()) {
			return kOfxStatReplyDefault;
		}
		// A pen-down during a drag means the host lost the pen-up: the drag ends where it is.
		if (control_->dragging()) {
			changedInDrag_ = control_->penUp(args.penPosition, modifiers_, geometry) || changedInDrag_;
			endEdit();
		}
		// One edit per press and drag, opened before the press, so the host undoes a vertex
		// insert or delete together with the drag that follows it.
		if (!editing_ && control_->pressTarget(args.penPosition, modifiers_, geometry) != 0) {
			beginEdit();
			changedInDrag_ = false;
		}
		changed = control_->penDown(args.penPosition, modifiers_, geometry);
		handled = control_->dragging();
		if (!handled) {
			closeEdit();
		}
		break;
	case Action::InteractPenMotion:
		handled = control_->dragging();
		changed = control_->penMotion(args.penPosition, modifiers_, geometry);
		if (!handled && changed) {
			// A hover change asks the host to redraw.
			const Suites& suites = host_.suites();
			if (suites.interact != nullptr && suites.interact->interactRedraw != nullptr) {
				suites.interact->interactRedraw(static_cast<OfxInteractHandle>(handle_));
			}
		}
		break;
	case Action::InteractPenUp:
		handled = control_->dragging();
		changed = control_->penUp(args.penPosition, modifiers_, geometry);
		changedInDrag_ = changedInDrag_ || changed;
		endEdit();
		break;
	default:
		break;
	}
	changedInDrag_ = changedInDrag_ || changed;
	return handled ? kOfxStatOK : kOfxStatReplyDefault;
}

void OverlayInteract::beginEdit()
{
	editing_ = true;
	editOpen_ = host_.beginEdit("Overlay").ok();
}

void OverlayInteract::closeEdit()
{
	editing_ = false;
	if (editOpen_) {
		editOpen_ = false;
		if (!effectLife_.expired()) {
			host_.endEdit();
		}
	}
}

void OverlayInteract::endEdit()
{
	if (!editing_) {
		return;
	}
	closeEdit();
	if (changedInDrag_) {
		owner_->flush();
	}
	changedInDrag_ = false;
}

OfxStatus OverlayInteract::key(Action action, const InteractArgs& args)
{
	const OverlayGeometry geometry = geometryFor(args);
	OverlayModifier modifier{};
	const bool isModifier = interactModifierForKey(args.keySymbol, false, modifier);
	if (action == Action::InteractKeyDown || action == Action::InteractKeyRepeat) {
		applyModifier(args.keySymbol, true);
		if (isModifier) {
			// Modifier keys are read, never consumed.
			return kOfxStatReplyDefault;
		}
		const bool changed = control_->keyDown(args.keySymbol, modifiers_, geometry);
		if (changed) {
			owner_->flush();
		}
		return changed ? kOfxStatOK : kOfxStatReplyDefault;
	}
	applyModifier(args.keySymbol, false);
	return kOfxStatReplyDefault;
}

OFXGRIP_NAMESPACE_END
