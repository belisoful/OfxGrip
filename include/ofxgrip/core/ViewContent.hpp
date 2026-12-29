// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ViewContent.hpp
	@brief What a view in the plug-in's window shows and how it answers the mouse and the keyboard.

	Introduced in OfxGrip 0.5.0. A content holds no platform type. It draws through the `DrawKit`
	the overlays use, so one editor runs in a view of any platform and in a test.

	Positions and sizes are in points, with the origin at the lower left and y up. The platform's
	view sets the size, passes each event on, and redraws after `invalidate`. Every call arrives on
	the thread windows belong to.
*/
#pragma once

#include <ofxgrip/core/NativeWindow.hpp>
#include <ofxgrip/core/Overlay.hpp>

#include <functional>
#include <memory>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! A mouse event in a view. Introduced in OfxGrip 0.5.0. */
struct ViewMouse {
	Point2D position{};
	OverlayModifiers modifiers{};
	/*! 2 for the second press of a double click. */
	int clicks{1};
};

/*! One row of a view's contextual menu. A row without a title is a separator. Introduced in
    OfxGrip 0.5.0. */
struct ViewMenuItem {
	std::string title{};
	bool enabled{true};
	std::function<void()> action{};
};

/*! The content of a view. Introduced in OfxGrip 0.5.0. */
class ViewContent {
public:
	ViewContent() = default;
	virtual ~ViewContent() = default;
	ViewContent(const ViewContent&) = delete;
	ViewContent& operator=(const ViewContent&) = delete;

	const WindowSize& size() const noexcept { return size_; }
	void setSize(const WindowSize& size);

	virtual void draw(DrawKit& kit) = 0;
	virtual void mouseDown(const ViewMouse& mouse) { (void)mouse; }
	virtual void mouseDragged(const ViewMouse& mouse) { (void)mouse; }
	virtual void mouseUp(const ViewMouse& mouse) { (void)mouse; }
	/*! The mouse moved with no button down. */
	virtual void mouseMoved(const ViewMouse& mouse) { (void)mouse; }
	virtual void mouseExited() {}
	/*! The wheel or the trackpad scrolled by a distance in points. A positive y shows what lies above,
	    and a positive x what lies to the left. False leaves it to the window. Introduced in
	    OfxGrip 0.5.0. */
	virtual bool scrolled(const Point2D& position, const Point2D& distance) { (void)position; (void)distance; return false; }
	/*! Handles a key, as an OpenFX key symbol. False leaves the key to the window. */
	virtual bool keyDown(int keySymbol, OverlayModifiers modifiers) { (void)keySymbol; (void)modifiers; return false; }
	/*! The contextual menu at a position. No rows show no menu. */
	virtual std::vector<ViewMenuItem> menu(const Point2D& position) { (void)position; return {}; }
	/*! The text of the system's tooltip, or empty for none. Read after each draw. */
	virtual std::string toolTip() const { return {}; }

	/*! The view entered a window, or left it. Introduced in OfxGrip 0.5.0. */
	virtual void movedToWindow(bool inWindow) { (void)inWindow; }

	/*! Asks the view to draw again. The platform's view sets it. */
	std::function<void()> invalidate;

protected:
	void redraw() const
	{
		if (invalidate) {
			invalidate();
		}
	}

private:
	WindowSize size_;
};

/*! A platform view that shows a content, for `WindowExtension::setContentView`. The view keeps the
    content alive. Null off the main thread, without a content, and where the platform has no view.
    On macOS the view's class compiles into each bundle that `ofxgrip_add_plugin` builds, and a
    binary built another way gets null. Introduced in OfxGrip 0.5.0. */
NativeView makeContentView(const std::shared_ptr<ViewContent>& content, const WindowSize& size);

OFXGRIP_NAMESPACE_END
