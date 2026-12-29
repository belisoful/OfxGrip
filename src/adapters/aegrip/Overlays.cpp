// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Overlays.hpp"

#include <ofxgrip/core/OverlayPath.hpp>

#include <algorithm>
#include <utility>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

/*! The space between a panel and the layer's edge, or the next panel, in screen pixels. */
constexpr double kMargin = 8;

/*! A canvas whose origin and unit lie anywhere on another one. */
struct Placement {
	Point2D origin;
	double unit{1};
	Point2D out(const Point2D& p) const noexcept { return {origin.x + p.x * unit, origin.y + p.y * unit}; }
	Point2D in(const Point2D& p) const noexcept { return {(p.x - origin.x) / unit, (p.y - origin.y) / unit}; }
};

class PlacedDrawKit final : public DrawKit {
public:
	PlacedDrawKit(DrawKit& kit, const Placement& placement) : kit_(kit), placement_(placement) {}
	OverlayColor standardColor(OverlayColorRole role) override { return kit_.standardColor(role); }
	void setColor(const OverlayColor& color) override { kit_.setColor(color); }
	void setLineWidth(float width) override { kit_.setLineWidth(width); }
	void setStipple(OverlayStipple pattern) override { kit_.setStipple(pattern); }
	void lines(const std::vector<Point2D>& points) override { kit_.lines(placed(points)); }
	void lineStrip(const std::vector<Point2D>& points) override { kit_.lineStrip(placed(points)); }
	void lineLoop(const std::vector<Point2D>& points) override { kit_.lineLoop(placed(points)); }
	void rectangle(const Point2D& a, const Point2D& b) override { kit_.rectangle(placement_.out(a), placement_.out(b)); }
	void polygon(const std::vector<Point2D>& points) override { kit_.polygon(placed(points)); }
	void ellipse(const Point2D& a, const Point2D& b) override { kit_.ellipse(placement_.out(a), placement_.out(b)); }
	void text(const std::string& utf8, const Point2D& position, OverlayTextAlign align) override { kit_.text(utf8, placement_.out(position), align); }
	Point2D textSize(const std::string& utf8) override { return kit_.textSize(utf8); }
	void image(const ImageView& view, const Point2D& a, const Point2D& b) override { kit_.image(view, placement_.out(a), placement_.out(b)); }

private:
	std::vector<Point2D> placed(std::vector<Point2D> points) const
	{
		for (Point2D& p : points) {
			p = placement_.out(p);
		}
		return points;
	}
	DrawKit& kit_;
	Placement placement_;
};

/*! The handle of a point parameter. The adapter draws it, so the host reports no change for a drag. */
class LayerPointPart final : public PointHandlePart {
public:
	LayerPointPart(int partId, ParameterId native, ParameterId id, ControlHost& host) : PointHandlePart(partId, native), id_(id), host_(host) {}
	bool drag(const Point2D& at, const Point2D& delta, OverlayModifiers modifiers, const OverlayGeometry& geometry) override
	{
		if (host_.controlWrites(id_) || !PointHandlePart::drag(at, delta, modifiers, geometry)) {
			return false;
		}
		host_.pointMoved(id_);
		return true;
	}

private:
	ParameterId id_;
	ControlHost& host_;
};

/*! The path of a path parameter, while its checkbox is on. The adapter draws it, so the host reports no
    change for an edit. */
class LayerPathPart final : public PathPart {
public:
	LayerPathPart(int partId, ParameterId native, ParameterId id, ParameterId open, ControlHost& host)
	: PathPart(partId, native, kPathPartAll | static_cast<std::uint8_t>(PathPartOption::Drawing)), id_(id), open_(open), host_(host)
	{
	}
	bool hitTest(const Point2D& at, const OverlayGeometry& geometry) override { return isOpen(geometry) && PathPart::hitTest(at, geometry); }
	bool penDown(const Point2D& at, OverlayModifiers modifiers, const OverlayGeometry& geometry) override
	{
		return tell(geometry, [&] { return PathPart::penDown(at, modifiers, geometry); });
	}
	bool doubleClick(const Point2D& at, OverlayModifiers modifiers, const OverlayGeometry& geometry) override
	{
		return tell(geometry, [&] { return PathPart::doubleClick(at, modifiers, geometry); });
	}
	bool drag(const Point2D& at, const Point2D& delta, OverlayModifiers modifiers, const OverlayGeometry& geometry) override
	{
		return tell(geometry, [&] { return PathPart::drag(at, delta, modifiers, geometry); });
	}
	bool keyDown(int keySymbol, OverlayModifiers modifiers, const OverlayGeometry& geometry) override
	{
		return isOpen(geometry) && tell(geometry, [&] { return PathPart::keyDown(keySymbol, modifiers, geometry); });
	}
	void draw(DrawKit& kit, bool selected, const OverlayGeometry& geometry) override
	{
		if (isOpen(geometry)) {
			PathPart::draw(kit, selected, geometry);
		}
	}

private:
	bool isOpen(const OverlayGeometry& geometry) const
	{
		double on = 0;
		return control()->parameters().getNumber(open_, geometry.time, on) && on != 0;
	}
	/*! Runs an event, and tells the effect when it changed the path. */
	template <typename Event>
	bool tell(const OverlayGeometry& geometry, const Event& event)
	{
		PathData before;
		static_cast<void>(read(geometry.time, before));
		const bool taken = event();
		PathData after;
		if (taken && read(geometry.time, after) && after != before) {
			host_.pointMoved(id_);
		}
		return taken;
	}

	ParameterId id_;
	ParameterId open_;
	ControlHost& host_;
};

/*! A place no part covers. */
constexpr Point2D kNowhere{-1e9, -1e9};

/*! A whole control as one part of another. */
class ControlPart : public OverlayPart {
public:
	ControlPart(int partId, std::unique_ptr<EffectControl> inner) : OverlayPart(partId), inner_(std::move(inner)) {}

	/*! The pointer moved with no button down. `over` states whether it is on this part. */
	virtual bool hover(const Point2D& at, bool over, OverlayModifiers modifiers, const OverlayGeometry& geometry)
	{
		if (over || over_) {
			point(over ? at : kNowhere, modifiers, geometry);
		}
		over_ = over;
		return std::exchange(hoverChanged_, false);
	}
	/*! The end of a drag. */
	virtual bool release(const Point2D& at, OverlayModifiers modifiers, const OverlayGeometry& geometry)
	{
		const UiParameters::UserEvent event(inner_->params());
		return inner_->penUp(at, modifiers, geometry);
	}

	bool hitTest(const Point2D& at, const OverlayGeometry& geometry) override
	{
		// A control that overrides the events tells what it hits by its hovered part alone.
		point(at, {}, geometry);
		over_ = inner_->hoveredPart() != 0;
		return over_;
	}
	bool penDown(const Point2D& at, OverlayModifiers modifiers, const OverlayGeometry& geometry) override
	{
		const UiParameters::UserEvent event(inner_->params());
		return inner_->penDown(at, modifiers, geometry);
	}
	bool drag(const Point2D& at, const Point2D&, OverlayModifiers modifiers, const OverlayGeometry& geometry) override
	{
		const UiParameters::UserEvent event(inner_->params());
		return inner_->dragging() && inner_->penMotion(at, modifiers, geometry);
	}
	bool keyDown(int keySymbol, OverlayModifiers modifiers, const OverlayGeometry& geometry) override
	{
		const UiParameters::UserEvent event(inner_->params());
		return inner_->keyDown(keySymbol, modifiers, geometry);
	}
	void draw(DrawKit& kit, bool, const OverlayGeometry& geometry) override { inner_->draw(kit, geometry); }
	// The control inside applies the modifiers.
	bool handlesConstrainDrag() const override { return true; }
	bool handlesFineDrag() const override { return true; }

private:
	void point(const Point2D& at, OverlayModifiers modifiers, const OverlayGeometry& geometry)
	{
		if (!inner_->dragging()) {
			hoverChanged_ = inner_->penMotion(at, modifiers, geometry) || hoverChanged_;
		}
	}

	std::unique_ptr<EffectControl> inner_;
	bool over_{false};
	bool hoverChanged_{false};
};

/*! The panel of a parameter's control, at the lower left of the layer. The open panels stack up. */
class PanelPart final : public ControlPart {
public:
	PanelPart(int partId, std::unique_ptr<EffectControl> inner, const ParamSpec& spec, ParameterId open, const PanelPart* below)
	: ControlPart(partId, std::move(inner)), width_(spec.controlWidth), height_(spec.controlHeight), open_(open), below_(below)
	{
	}

	bool hitTest(const Point2D& at, const OverlayGeometry& geometry) override
	{
		if (!isOpen(geometry)) {
			return false;
		}
		// The whole panel takes a press, so nothing behind it does.
		const Point2D p = placement(geometry).in(at);
		return p.x >= 0 && p.y >= 0 && p.x <= width_ && p.y <= height_;
	}
	bool hover(const Point2D& at, bool over, OverlayModifiers modifiers, const OverlayGeometry& geometry) override { return ControlPart::hover(placement(geometry).in(at), over, modifiers, inside(geometry)); }
	bool release(const Point2D& at, OverlayModifiers modifiers, const OverlayGeometry& geometry) override { return ControlPart::release(placement(geometry).in(at), modifiers, inside(geometry)); }
	bool penDown(const Point2D& at, OverlayModifiers modifiers, const OverlayGeometry& geometry) override { return ControlPart::penDown(placement(geometry).in(at), modifiers, inside(geometry)); }
	bool drag(const Point2D& at, const Point2D& delta, OverlayModifiers modifiers, const OverlayGeometry& geometry) override { return ControlPart::drag(placement(geometry).in(at), delta, modifiers, inside(geometry)); }
	bool keyDown(int keySymbol, OverlayModifiers modifiers, const OverlayGeometry& geometry) override { return isOpen(geometry) && ControlPart::keyDown(keySymbol, modifiers, inside(geometry)); }
	void draw(DrawKit& kit, bool selected, const OverlayGeometry& geometry) override
	{
		if (!isOpen(geometry)) {
			return;
		}
		PlacedDrawKit placed(kit, placement(geometry));
		ControlPart::draw(placed, selected, inside(geometry));
	}

private:
	bool isOpen(const OverlayGeometry& geometry) const
	{
		double on = 0;
		return control()->parameters().getNumber(open_, geometry.time, on) && on != 0;
	}
	/*! The top of the panels up to this one, in screen pixels from the layer's lower edge. */
	double top(const OverlayGeometry& geometry) const { return base(geometry) + (isOpen(geometry) ? kMargin + height_ : 0); }
	double base(const OverlayGeometry& geometry) const { return below_ != nullptr ? below_->top(geometry) : 0; }
	Placement placement(const OverlayGeometry& geometry) const
	{
		const double unit = geometry.unitsPerPixel();
		return {{geometry.imageBounds.x1 + kMargin * unit, geometry.imageBounds.y1 + (base(geometry) + kMargin) * unit}, unit};
	}
	OverlayGeometry inside(const OverlayGeometry& geometry) const
	{
		OverlayGeometry out = geometry;
		out.imageBounds = {0, 0, width_, height_};
		out.pixelScale = {1, 1};
		return out;
	}

	double width_;
	double height_;
	ParameterId open_;
	const PanelPart* below_;
};

/*! The overlay. It tells the controls inside of the pointer and of the end of a drag, which no part hears of. */
class EffectOverlay final : public OverlayControl {
public:
	using OverlayControl::OverlayControl;

	void addControl(std::unique_ptr<ControlPart> part)
	{
		controls_.push_back(part.get());
		addPart(std::move(part));
	}
	bool penMotion(const Point2D& at, OverlayModifiers modifiers, const OverlayGeometry& geometry) override
	{
		bool changed = OverlayControl::penMotion(at, modifiers, geometry);
		if (dragging()) {
			return changed;
		}
		for (ControlPart* control : controls_) {
			changed = control->hover(at, control->partId() == hoveredPart(), modifiers, geometry) || changed;
		}
		return changed;
	}
	bool penUp(const Point2D& at, OverlayModifiers modifiers, const OverlayGeometry& geometry) override
	{
		const int active = activePart();
		bool changed = OverlayControl::penUp(at, modifiers, geometry);
		for (ControlPart* control : controls_) {
			if (control->partId() == active) {
				changed = control->release(at, modifiers, geometry) || changed;
			}
		}
		return changed;
	}

private:
	std::vector<ControlPart*> controls_;
};

bool isPoint(const ParamSpec& spec) noexcept
{
	return spec.type == ParamType::Point && !spec.hidden;
}

}  // namespace

bool hasOverlay(const EffectDeclaration& declaration) noexcept
{
	const std::deque<ParamSpec>& specs = declaration.params().specs();
	const auto draws = [](const ParamSpec& spec) { return (spec.hasControl() && !spec.isText()) || isPoint(spec) || (spec.type == ParamType::Path && !spec.hidden); };
	return declaration.descriptor().drawsOverlay || std::any_of(specs.begin(), specs.end(), draws);
}

std::unique_ptr<OverlayControl> makeOverlay(const EffectDeclaration& declaration, const ParameterMap& map, OverlayParameters& native, ControlHost& host, UiParameters& overlay, UiParameters& panels)
{
	auto out = std::make_unique<EffectOverlay>(native);
	int partId = 0;
	// The last part added lies on top. An open path takes every press on the image, so it is the lowest.
	for (const ParamSpec& spec : declaration.params().specs()) {
		if (const BooleanParam* open = spec.type == ParamType::Path && !spec.hidden ? map.panelSwitch(spec.id) : nullptr) {
			out->addPart(std::make_unique<LayerPathPart>(++partId, map.nativeId(spec.id), spec.id, open->id, host));
		}
	}
	for (const ParamSpec& spec : declaration.params().specs()) {
		if (isPoint(spec) && map.nativeId(spec.id) != kParameterIdNone) {
			out->addPart(std::make_unique<LayerPointPart>(++partId, map.nativeId(spec.id), spec.id, host));
		}
	}
	if (declaration.descriptor().drawsOverlay) {
		if (std::unique_ptr<EffectControl> control = declaration.effect().createOverlay(overlay)) {
			out->addControl(std::make_unique<ControlPart>(++partId, std::move(control)));
		}
	}
	const PanelPart* below = nullptr;
	for (const ParamSpec& spec : declaration.params().specs()) {
		const BooleanParam* open = spec.type == ParamType::Path ? nullptr : map.panelSwitch(spec.id);
		std::unique_ptr<EffectControl> control = open != nullptr ? declaration.effect().createControl(spec.id, panels) : nullptr;
		if (control != nullptr) {
			auto panel = std::make_unique<PanelPart>(++partId, std::move(control), spec, open->id, below);
			below = panel.get();
			out->addControl(std::move(panel));
		}
	}
	return out;
}

OFXGRIP_AEGRIP_NAMESPACE_END
