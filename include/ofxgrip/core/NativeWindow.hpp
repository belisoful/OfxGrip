// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  NativeWindow.hpp
	@brief A window the plug-in opens inside the host's process.

	Introduced in OfxGrip 0.5.0. OpenFX gives a plug-in no window and no inspector view, so a
	plug-in opens its own:

	- macOS: a floating `NSPanel`, from the Mac platform module. It stays above the host's main
	  window, and the host keeps the keyboard until a control in the panel needs it.
	- Windows: a tool window that the host's main window owns. It stays above that window, and the
	  host keeps the keyboard until the user clicks the tool window.
	- Elsewhere: the window a provider registers with `setNativeWindowFactory`. Without one,
	  `makeNativeWindow` returns null.

	Every call is made on the host's main thread. On Windows it is the thread that owns the host's
	main window. `isWindowThread` tells whether the caller is on it. The exception is destruction,
	which any thread may do: the window then closes on the main thread soon after, and its handler
	never runs again.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

/*! A platform view: an `NSView*` on macOS, an `HWND` on Windows. The pointer owns the view, so
    its deleter releases it. Introduced in OfxGrip 0.5.0. */
using NativeView = std::shared_ptr<void>;

/*! Wraps a platform view. On macOS the result retains the `NSView`, and the release happens on
    the main thread. Elsewhere the result does not own the view. Null gives null. Introduced in
    OfxGrip 0.5.0. */
NativeView retainNativeView(void* view);

/*! Width and height in points. Introduced in OfxGrip 0.5.0. */
struct WindowSize {
	double width{0};
	double height{0};
	bool operator==(const WindowSize&) const = default;
};

/*! What a window opens as. Introduced in OfxGrip 0.5.0. */
struct WindowRequest {
	std::string title;
	/*! The content size the window opens at, and its minimum when it is resizable. */
	WindowSize size;
	/*! The largest content size. A window without one has a fixed size. */
	std::optional<WindowSize> maximumSize;
};

/*! An open window. Destroying it closes the window without running the closed handler.
    Introduced in OfxGrip 0.5.0. */
class NativeWindow {
public:
	virtual ~NativeWindow() = default;
	NativeWindow(const NativeWindow&) = delete;
	NativeWindow& operator=(const NativeWindow&) = delete;

	/*! Puts the window on screen, in front of the host's windows. */
	virtual void show() = 0;
	/*! Gives an open window the sizes of another request. A window without a maximum takes `size`. One
	    with a maximum keeps its own size within the two. The upper left corner stays. A provider's
	    window that does not override this keeps its sizes. Introduced in OfxGrip 0.5.0. */
	virtual void resize(const WindowSize& size, const std::optional<WindowSize>& maximumSize);
	/*! The platform view that holds the content. */
	virtual void* parentView() const noexcept = 0;
	/*! Fills the window with a view, or empties it with null. The view follows the window's size. */
	virtual void setContent(NativeView view) = 0;

protected:
	NativeWindow() = default;
};

/*! Makes a window. The handler runs once on the main thread when the user closes the window, and
    it may destroy the window. On Windows it also runs when the host destroys its main window, which
    takes the plug-in's window with it. */
using NativeWindowFactory = std::unique_ptr<NativeWindow> (*)(const WindowRequest& request, std::function<void()> closed);

/*! Replaces the platform's window, or restores it with null. For a provider and for tests.
    Introduced in OfxGrip 0.5.0. */
void setNativeWindowFactory(NativeWindowFactory factory) noexcept;

/*! Makes a window that is not on screen yet. Null for an empty size, off the main thread, and
    where the platform has no window or the process has no user interface. Introduced in
    OfxGrip 0.5.0. */
std::unique_ptr<NativeWindow> makeNativeWindow(const WindowRequest& request, std::function<void()> closed);

/*! Whether the caller is on the thread windows belong to. Always true where the platform has no
    window. Introduced in OfxGrip 0.5.0. */
bool isWindowThread() noexcept;

/*! Runs work on the thread windows belong to, later and in order, from any thread. False where the
    platform has no window, and the work does not run. On Windows, another thread's first post needs
    the host's main window. When the system then refuses the hook that reaches the window thread, the
    work waits for the next post. Introduced in OfxGrip 0.5.0. */
bool postToWindowThread(std::function<void()> work);

/*! Removes what the windows leave in the host's process, before the host unloads the binary. The
    adapter calls it on the last unload action. On Windows, `postToWindowThread` then answers false
    until a window or a view is made again, or `resumeWindowPlatform` is called. Nothing happens
    elsewhere. Introduced in OfxGrip 0.5.0. */
void releaseWindowPlatform() noexcept;

/*! Lets `postToWindowThread` take work again after `releaseWindowPlatform`. The adapter calls it on the
    first load action, because a host can load a plug-in again that is still in memory. Nothing
    happens elsewhere. Introduced in OfxGrip 0.5.0. */
void resumeWindowPlatform() noexcept;

OFXGRIP_NAMESPACE_END
