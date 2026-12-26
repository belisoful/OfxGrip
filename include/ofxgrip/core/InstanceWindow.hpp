// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InstanceWindow.hpp
	@brief The one window of an effect instance.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripWindow` without its effect. Final Cut Pro and
	Motion create the window for FxGrip. An OpenFX host creates none, so this opens a `NativeWindow`. A
	native effect adds an `EffectWindow`, and an effect of the FxGrip adapter loads a `WindowExtension`.

	- An instance has at most one window. Presenting again brings the open one to the front.
	- The content view belongs to this object. It survives a close and fills the next window.
	- The user can close the window at any time.

	Present from a button: hosts deliver a button's click on their main thread. A control in the
	window runs outside any host action, so it writes parameters inside an edit scope.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/NativeWindow.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

/*! The window. Every method runs on the host's main thread. Introduced in OfxGrip 0.5.0. */
class InstanceWindow {
public:
	/*! The window's title. Empty takes the effect's name. Read when a window opens. */
	std::string title;
	/*! Runs when the user closes the window. It may present the window again. */
	std::function<void()> onClosed;

	/*! Opens a window of a fixed content size, or gives the open one that size and brings it to the front.
	    `WrongPhase` off the main thread, and `Unsupported` where no window can open. */
	Error present(const WindowSize& size);
	/*! Opens a window that resizes between two content sizes, starting at the smallest. An open window
	    keeps its size when it lies between them. */
	Error present(const WindowSize& minimum, const WindowSize& maximum);
	/*! Closes the window. Returns whether one was open. `onClosed` does not run. */
	bool close();
	bool presented() const noexcept { return window_ != nullptr; }

	/*! The platform view that holds the content, or null while no window is open. */
	void* parentView() const noexcept { return window_ == nullptr ? nullptr : window_->parentView(); }
	const NativeView& contentView() const noexcept { return content_; }
	/*! Sets the view the window shows. An open window swaps it in place. */
	void setContentView(NativeView view);

protected:
	InstanceWindow() = default;
	~InstanceWindow() = default;
	InstanceWindow(const InstanceWindow&) = delete;
	InstanceWindow& operator=(const InstanceWindow&) = delete;
	/*! The effect's name. */
	virtual std::string effectName() const = 0;

private:
	Error open(WindowRequest request);

	NativeView content_;
	std::unique_ptr<NativeWindow> window_;
	WindowSize size_;
	std::optional<WindowSize> maximumSize_;
};

OFXGRIP_NAMESPACE_END
