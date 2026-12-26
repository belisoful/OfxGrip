// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  WindowExtension.hpp
	@brief The extension that manages an effect instance's one window.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripWindow`. Final Cut Pro and Motion create
	the window for FxGrip. An OpenFX host creates none, so the extension opens a `NativeWindow`.

	- An instance has at most one window. Presenting again brings the open one to the front.
	- The content view belongs to the extension. It survives a close and fills the next window.
	- The user can close the window at any time. The extension notices, so a plug-in has no
	  counterpart of `noteWindowClosed` to call.
	- The window closes when the instance is destroyed. A host can keep a deleted effect's
	  instance alive for its undo, and the window then stays open.

	Present from a button: hosts deliver a button's click on their main thread. A control in the
	window runs outside any host action, so it writes parameters inside an edit scope.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/adapters/fxgrip/Extension.hpp>
#include <ofxgrip/core/NativeWindow.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The extension's registry key. Introduced in OfxGrip 0.5.0. */
inline constexpr std::string_view kWindowExtensionKey = "Window";

/*! The window extension. Every method runs on the host's main thread. Introduced in
    OfxGrip 0.5.0. */
class WindowExtension final : public Extension {
public:
	std::string name() const override { return std::string(kWindowExtensionKey); }
	std::vector<EventId> interests() const override { return {EventId::DestroyInstance}; }
	void handle(Event& event) override;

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

private:
	Error open(WindowRequest request);

	NativeView content_;
	std::unique_ptr<NativeWindow> window_;
	WindowSize size_;
	std::optional<WindowSize> maximumSize_;
};

OFXGRIP_FXGRIP_NAMESPACE_END
