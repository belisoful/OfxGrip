// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/ContentControl.hpp>

#include <ofxgrip/adapters/aegrip/RowContent.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

constexpr double kMenuWidth = 180;
constexpr double kMenuRowHeight = 18;
constexpr double kMenuPadding = 6;
constexpr int kEscape = 0xFF1B;  // The X11 symbol, which OpenFX uses.
constexpr OverlayColor kMenuFill{0.16f, 0.16f, 0.16f, 1};
constexpr OverlayColor kMenuChosen{0.1f, 0.35f, 0.75f, 1};
constexpr OverlayColor kMenuEdge{0.45f, 0.45f, 0.45f, 1};

bool canChoose(const ViewMenuItem& row) noexcept
{
	return !row.title.empty() && row.enabled && row.action != nullptr;
}

}  // namespace

ContentControl::ContentControl(UiParameters& params, std::shared_ptr<ViewContent> content, std::function<void()> refresh) : EffectControl(params), content_(std::move(content)), refresh_(std::move(refresh))
{
	if (content_ == nullptr) {
		throw OfxGripException(Error::make(ErrorCode::BadHandle, "The effect failed.", "a panel has no content"));
	}
	content_->invalidate = [this] { redraw_ = true; };
}

void ContentControl::prepare(const OverlayGeometry& geometry)
{
	if (pressed_) {
		return;
	}
	content_->setSize({std::round(geometry.imageBounds.width()), std::round(geometry.imageBounds.height())});
	if (refresh_) {
		refresh_();
	}
}

double ContentControl::now() const
{
	return clock ? clock() : std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool ContentControl::takeRedraw() noexcept
{
	return std::exchange(redraw_, false);
}

// ---- the menu --------------------------------------------------------------------------------------------

std::optional<RectD> ContentControl::menuRow(std::size_t index) const noexcept
{
	if (index >= menu_.size()) {
		return std::nullopt;
	}
	const double top = menuCorner_.y - static_cast<double>(index) * menuRowSize_.height;
	return RectD{menuCorner_.x, top - menuRowSize_.height, menuCorner_.x + menuRowSize_.width, top};
}

std::optional<std::size_t> ContentControl::menuIndexAt(const Point2D& point) const noexcept
{
	for (std::size_t i = 0; i < menu_.size(); ++i) {
		const RectD row = *menuRow(i);
		if (point.x >= row.x1 && point.x < row.x2 && point.y >= row.y1 && point.y < row.y2) {
			return i;
		}
	}
	return std::nullopt;
}

void ContentControl::drawMenu(DrawKit& kit) const
{
	const RectD first = *menuRow(0);
	const RectD last = *menuRow(menu_.size() - 1);
	kit.setColor(kMenuFill);
	kit.rectangle({last.x1, last.y1}, {first.x2, first.y2});
	kit.setLineWidth(1);
	for (std::size_t i = 0; i < menu_.size(); ++i) {
		const RectD row = *menuRow(i);
		const double middle = (row.y1 + row.y2) / 2;
		if (menu_[i].title.empty()) {
			kit.setColor(kMenuEdge);
			kit.lines({{row.x1, middle}, {row.x2, middle}});
			continue;
		}
		if (menuHover_ == i && canChoose(menu_[i])) {
			kit.setColor(kMenuChosen);
			kit.rectangle({row.x1, row.y1}, {row.x2, row.y2});
		}
		const std::string title = fittingText(kit, menu_[i].title, row.width() - 2 * kMenuPadding);
		kit.setColor(canChoose(menu_[i]) ? kit.standardColor(OverlayColorRole::Text) : kMenuEdge);
		kit.text(title, {row.x1 + kMenuPadding, middle - kit.textSize(title).y / 2}, OverlayTextAlign::LeftBottom);
	}
	kit.setColor(kMenuEdge);
	kit.lineLoop({{last.x1, last.y1}, {first.x2, last.y1}, {first.x2, first.y2}, {last.x1, first.y2}});
}

// ---- the events ------------------------------------------------------------------------------------------

bool ContentControl::penDown(const Point2D& point, OverlayModifiers modifiers, const OverlayGeometry& geometry)
{
	if (!menu_.empty()) {
		const std::optional<std::size_t> chosen = menuIndexAt(point);
		const std::vector<ViewMenuItem> rows = std::exchange(menu_, {});
		if (chosen && canChoose(rows[*chosen])) {
			rows[*chosen].action();
		}
		return true;
	}
	prepare(geometry);
	if (modifiers.isContextMenu(macConvention)) {
		menu_ = content_->menu(point);
		menuHover_.reset();
		const RectD& panel = geometry.imageBounds;
		menuRowSize_ = {std::min(kMenuWidth, panel.width()), std::min(kMenuRowHeight, panel.height() / static_cast<double>(std::max<std::size_t>(menu_.size(), 1)))};
		menuCorner_ = {std::clamp(point.x, 0.0, panel.width() - menuRowSize_.width), std::max(point.y, menuRowSize_.height * static_cast<double>(menu_.size()))};
		return takeRedraw() || !menu_.empty();
	}
	const double pressedAt = now();
	const bool again = lastPress_ >= 0 && pressedAt - lastPress_ < doubleClickInterval;
	lastPress_ = again ? -1 : pressedAt;
	pressed_ = true;
	content_->mouseDown({point, modifiers, again ? 2 : 1});
	return takeRedraw();
}

bool ContentControl::penMotion(const Point2D& point, OverlayModifiers modifiers, const OverlayGeometry& geometry)
{
	if (pressed_) {
		content_->mouseDragged({point, modifiers, 1});
		return takeRedraw();
	}
	if (!menu_.empty()) {
		return menuHover_ != std::exchange(menuHover_, menuIndexAt(point));
	}
	const bool inside = point.x >= 0 && point.y >= 0 && point.x <= geometry.imageBounds.width() && point.y <= geometry.imageBounds.height();
	if (inside) {
		content_->mouseMoved({point, modifiers, 1});
	} else if (inside_) {
		content_->mouseExited();
	}
	inside_ = inside;
	return takeRedraw();
}

bool ContentControl::penUp(const Point2D& point, OverlayModifiers modifiers, const OverlayGeometry&)
{
	if (!pressed_) {
		return false;
	}
	content_->mouseUp({point, modifiers, 1});
	pressed_ = false;
	return takeRedraw();
}

bool ContentControl::keyDown(int keySymbol, OverlayModifiers modifiers, const OverlayGeometry& geometry)
{
	if (!menu_.empty()) {
		if (keySymbol != kEscape) {
			return false;
		}
		menu_.clear();
		return true;
	}
	prepare(geometry);
	const bool taken = content_->keyDown(keySymbol, modifiers);
	return takeRedraw() || taken;
}

void ContentControl::draw(DrawKit& kit, const OverlayGeometry& geometry)
{
	prepare(geometry);
	content_->draw(kit);
	if (!menu_.empty()) {
		drawMenu(kit);
	}
	redraw_ = false;
}

OFXGRIP_AEGRIP_NAMESPACE_END
