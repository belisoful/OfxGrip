// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/CurveSetEditor.hpp>

#include <algorithm>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

// FxGrip's metrics, in points.
constexpr double kStripHeight = 72;
constexpr double kLabelHeight = 16;
constexpr double kSpacing = 6;

/*! Draws a strip in its own coordinates. */
class OffsetDrawKit final : public DrawKit {
public:
	OffsetDrawKit(DrawKit& target, const Point2D& origin) : target_(target), origin_(origin) {}
	OverlayColor standardColor(OverlayColorRole role) override { return target_.standardColor(role); }
	void setColor(const OverlayColor& color) override { target_.setColor(color); }
	void setLineWidth(float width) override { target_.setLineWidth(width); }
	void setStipple(OverlayStipple pattern) override { target_.setStipple(pattern); }
	void lines(const std::vector<Point2D>& points) override { target_.lines(moved(points)); }
	void lineStrip(const std::vector<Point2D>& points) override { target_.lineStrip(moved(points)); }
	void lineLoop(const std::vector<Point2D>& points) override { target_.lineLoop(moved(points)); }
	void rectangle(const Point2D& a, const Point2D& b) override { target_.rectangle(moved(a), moved(b)); }
	void polygon(const std::vector<Point2D>& points) override { target_.polygon(moved(points)); }
	void ellipse(const Point2D& a, const Point2D& b) override { target_.ellipse(moved(a), moved(b)); }
	void text(const std::string& utf8, const Point2D& position, OverlayTextAlign align) override { target_.text(utf8, moved(position), align); }
	Point2D textSize(const std::string& utf8) override { return target_.textSize(utf8); }
	void image(const ImageView& image, const Point2D& a, const Point2D& b) override { target_.image(image, moved(a), moved(b)); }

private:
	Point2D moved(const Point2D& p) const noexcept { return {p.x + origin_.x, p.y + origin_.y}; }
	std::vector<Point2D> moved(std::vector<Point2D> points) const
	{
		for (Point2D& p : points) {
			p = moved(p);
		}
		return points;
	}

	DrawKit& target_;
	Point2D origin_;
};

}  // namespace

CurveSetEditor::CurveSetEditor(std::span<const CurveChannel> channels, const CurveEditorStyle& style)
{
	strips_.reserve(channels.size());
	for (const CurveChannel& channel : channels) {
		auto editor = std::make_unique<CurveEditor>(channel.role, channel.domain, style);
		editor->onEdit = [this, channel](const CurveData& curve) { store(channel, curve, false); };
		editor->onCommit = [this, channel](const CurveData& curve) { store(channel, curve, true); };
		editor->invalidate = [this] { redraw(); };
		strips_.push_back({channel, std::move(editor)});
	}
}

void CurveSetEditor::setCurves(const CurveSet& set)
{
	set_ = set;
	for (const Strip& strip : strips_) {
		const CurveData* stored = set_.curve(strip.channel.key);
		strip.editor->setCurve(stored != nullptr ? *stored : CurveData::identity(strip.channel.role, strip.channel.domain));
	}
}

void CurveSetEditor::store(const CurveChannel& channel, const CurveData& curve, bool commit)
{
	set_.setCurve(channel.key, curve);
	// The handler may replace itself or set the curves.
	const std::function<void(const CurveSet&)> handler = commit ? onCommit : onEdit;
	if (handler) {
		const CurveSet set = set_;
		handler(set);
	}
}

// ---- Layout -------------------------------------------------------------------------------------

RectD CurveSetEditor::stripBounds(std::size_t index) const noexcept
{
	const double share = strips_.empty() ? 0.0 : size().height / static_cast<double>(strips_.size());
	const double top = size().height - share * static_cast<double>(index) - kLabelHeight;
	const double height = std::max(0.0, share - kLabelHeight - kSpacing);
	return {0, top - height, size().width, top};
}

WindowSize CurveSetEditor::preferredSize(double width) const noexcept
{
	return {width, static_cast<double>(strips_.size()) * (kLabelHeight + kStripHeight + kSpacing)};
}

void CurveSetEditor::layOut()
{
	for (std::size_t i = 0; i < strips_.size(); ++i) {
		const RectD b = stripBounds(i);
		const WindowSize share{b.x2 - b.x1, b.y2 - b.y1};
		if (strips_[i].editor->size() != share) {
			// The view is drawing or handling an event, so a new size asks for no further redraw.
			const std::function<void()> invalidateStrip = std::exchange(strips_[i].editor->invalidate, nullptr);
			strips_[i].editor->setSize(share);
			strips_[i].editor->invalidate = invalidateStrip;
		}
	}
}

const CurveSetEditor::Strip* CurveSetEditor::stripAt(const Point2D& position) const noexcept
{
	for (std::size_t i = 0; i < strips_.size(); ++i) {
		const RectD b = stripBounds(i);
		if (position.x >= b.x1 && position.x < b.x2 && position.y >= b.y1 && position.y < b.y2) {
			return &strips_[i];
		}
	}
	return nullptr;
}

ViewMouse CurveSetEditor::inside(const Strip& strip, const ViewMouse& mouse) const noexcept
{
	const RectD b = stripBounds(static_cast<std::size_t>(&strip - strips_.data()));
	ViewMouse out = mouse;
	out.position = {mouse.position.x - b.x1, mouse.position.y - b.y1};
	return out;
}

// ---- Events -------------------------------------------------------------------------------------

void CurveSetEditor::mouseDown(const ViewMouse& mouse)
{
	layOut();
	const Strip* strip = stripAt(mouse.position);
	pressed_ = strip != nullptr;
	if (strip != nullptr) {
		active_ = strip;
		strip->editor->mouseDown(inside(*strip, mouse));
	}
}

void CurveSetEditor::mouseDragged(const ViewMouse& mouse)
{
	// The pressed strip keeps the drag when it leaves the strip.
	if (pressed_) {
		active_->editor->mouseDragged(inside(*active_, mouse));
	}
}

void CurveSetEditor::mouseUp(const ViewMouse& mouse)
{
	if (std::exchange(pressed_, false)) {
		active_->editor->mouseUp(inside(*active_, mouse));
	}
}

void CurveSetEditor::mouseMoved(const ViewMouse& mouse)
{
	layOut();
	const Strip* strip = stripAt(mouse.position);
	if (strip != hovered_) {
		mouseExited();
		hovered_ = strip;
	}
	if (strip != nullptr) {
		strip->editor->mouseMoved(inside(*strip, mouse));
	}
}

void CurveSetEditor::mouseExited()
{
	if (const Strip* left = std::exchange(hovered_, nullptr)) {
		left->editor->mouseExited();
	}
}

bool CurveSetEditor::keyDown(int keySymbol, OverlayModifiers modifiers)
{
	return active_ != nullptr && active_->editor->keyDown(keySymbol, modifiers);
}

std::vector<ViewMenuItem> CurveSetEditor::menu(const Point2D& position)
{
	layOut();
	const Strip* strip = stripAt(position);
	return strip != nullptr ? strip->editor->menu(inside(*strip, {position, {}, 1}).position) : std::vector<ViewMenuItem>{};
}

std::string CurveSetEditor::toolTip() const
{
	const Strip* strip = hovered_ != nullptr ? hovered_ : active_;
	return strip != nullptr ? strip->editor->toolTip() : std::string();
}

// ---- Drawing ------------------------------------------------------------------------------------

void CurveSetEditor::draw(DrawKit& kit)
{
	layOut();
	for (std::size_t i = 0; i < strips_.size(); ++i) {
		const RectD b = stripBounds(i);
		kit.setColor(kit.standardColor(OverlayColorRole::Text));
		kit.text(strips_[i].channel.label, {b.x1 + 2, b.y2 + 2}, OverlayTextAlign::LeftBottom);
		OffsetDrawKit moved(kit, {b.x1, b.y1});
		strips_[i].editor->draw(moved);
	}
}

OFXGRIP_NAMESPACE_END
