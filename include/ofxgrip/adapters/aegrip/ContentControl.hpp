// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ContentControl.hpp
	@brief A parameter's panel that shows a view content: an editor, or a content of the author's.

	Introduced in OfxGrip 0.5.0. The editors of the tools (`GradientEditor`, `CurveSetEditor`, and others) are
	contents, which a window shows as well. In a panel they get the host's events, so what they report goes
	straight into the parameter, and the host can undo it.

	- The content has the size of the panel.
	- `refresh` runs before the content draws or takes a press. It shows the parameter's current value, which
	  an undo, a keyframe, or the current time can have changed. It does not run during a drag.
	- A Control-click on macOS opens the content's menu inside the panel. OpenFX reports no such click
	  elsewhere. The next press chooses a row or closes the menu, and Escape closes it.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/EffectControl.hpp>
#include <ofxgrip/core/ViewContent.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

using ofxgrip::DrawKit;
using ofxgrip::ViewContent;
using ofxgrip::ViewMenuItem;
using ofxgrip::ViewMouse;
using ofxgrip::WindowSize;

/*! The control. */
class ContentControl : public EffectControl {
public:
	ContentControl(UiParameters& params, std::shared_ptr<ViewContent> content, std::function<void()> refresh = {});

	ViewContent& content() noexcept { return *content_; }
	/*! Where a row of the open menu lies in the panel, or nothing while no menu is open. */
	std::optional<RectD> menuRow(std::size_t index) const noexcept;

	bool penDown(const Point2D& point, OverlayModifiers modifiers, const OverlayGeometry& geometry) override;
	bool penMotion(const Point2D& point, OverlayModifiers modifiers, const OverlayGeometry& geometry) override;
	bool penUp(const Point2D& point, OverlayModifiers modifiers, const OverlayGeometry& geometry) override;
	bool keyDown(int keySymbol, OverlayModifiers modifiers, const OverlayGeometry& geometry) override;
	void draw(DrawKit& kit, const OverlayGeometry& geometry) override;
	bool dragging() const noexcept override { return pressed_; }

private:
	/*! Gives the content the panel's size and the parameter's value. */
	void prepare(const OverlayGeometry& geometry);
	double now() const;
	/*! The row of the open menu at a point. */
	std::optional<std::size_t> menuIndexAt(const Point2D& point) const noexcept;
	void drawMenu(DrawKit& kit) const;
	/*! Whether the content asked to be drawn again since the last call. */
	bool takeRedraw() noexcept;

	std::shared_ptr<ViewContent> content_;
	std::function<void()> refresh_;
	std::vector<ViewMenuItem> menu_;
	Point2D menuCorner_;  /*!< The upper left corner of the open menu. */
	WindowSize menuRowSize_;
	std::optional<std::size_t> menuHover_;
	bool pressed_{false};
	bool inside_{false};
	bool redraw_{false};
	double lastPress_{-1};
};

OFXGRIP_AEGRIP_NAMESPACE_END
