// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ColorPicker.hpp
	@brief The system's color dialog, for a host that offers a plug-in none.

	Introduced in OfxGrip 0.5.0. OpenFX has no color dialog of its own. macOS shows its color panel with an
	OK and a Cancel button, and Windows its color dialog. Linux has no dialog that every desktop shares.

	- Call it on the thread windows belong to, inside a click the host reports, so the color can go into a
	  parameter.
	- It waits for the user, and the host can call the plug-in meanwhile. Hold no lock across it.
	- The numbers are sRGB as the dialog shows it. The host's working space is not applied.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>

#include <functional>
#include <optional>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

/*! Shows a color dialog and waits. Nothing for a cancel. Introduced in OfxGrip 0.5.0. */
using ColorPicker = std::function<Result<std::optional<RGB>>(const std::string& title, const RGB& start)>;

/*! Lets the user pick a color.

	@return Nothing when the user cancels. `WrongPhase` off the windows' thread and while another color
	dialog of this plug-in is open. `Unsupported` on Linux and in a process without a user interface.
	Introduced in OfxGrip 0.5.0. */
Result<std::optional<RGB>> pickColor(const std::string& title, const RGB& start);

/*! Replaces the system's dialog, for a provider and for tests. An empty one puts it back. Introduced in
    OfxGrip 0.5.0. */
void setColorPicker(ColorPicker replacement);

OFXGRIP_NAMESPACE_END
