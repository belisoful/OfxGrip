// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  WindowExtension.hpp
	@brief The extension that manages an effect instance's one window.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripWindow`. `InstanceWindow` describes how the
	window behaves. The user can close it at any time. The extension notices, so a plug-in has no
	counterpart of `noteWindowClosed` to call. The window closes when the instance is destroyed. A
	host can keep a deleted effect's instance alive for its undo, and the window then stays open.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/adapters/fxgrip/Extension.hpp>
#include <ofxgrip/core/InstanceWindow.hpp>

#include <string>
#include <vector>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The extension's registry key. Introduced in OfxGrip 0.5.0. */
inline constexpr std::string_view kWindowExtensionKey = "Window";

/*! The window extension. Every method runs on the host's main thread. Introduced in
    OfxGrip 0.5.0. */
class WindowExtension final : public Extension, public InstanceWindow {
public:
	std::string name() const override { return std::string(kWindowExtensionKey); }
	std::vector<EventId> interests() const override { return {EventId::DestroyInstance}; }
	void handle(Event& event) override;

private:
	std::string effectName() const override;
};

OFXGRIP_FXGRIP_NAMESPACE_END
