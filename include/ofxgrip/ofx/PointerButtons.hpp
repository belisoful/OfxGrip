// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  PointerButtons.hpp
	@brief The operating system's pointer button state, for a host that states no button.

	Introduced in OfxGrip 0.5.0. OpenFX's pen actions carry no button. Natron sends a right-click
	as a pen-down identical to a left one and then opens its own menu, so the pen-up never
	arrives (Q-NATRON-013). The overlay asks the operating system at pen-down instead.

	- macOS: CoreGraphics's combined session state for the right button.
	- Windows: `GetAsyncKeyState` for the button the user's swap setting makes secondary.
	- Linux: no reading; the button reads as up.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

OFXGRIP_NAMESPACE_BEGIN

/*! Whether the secondary (context-menu) pointer button is down now. */
bool secondaryPointerButtonDown() noexcept;

/*! A replacement for the operating system reading, or null to restore it. For tests. */
using PointerButtonProbe = bool (*)() noexcept;
void setSecondaryPointerButtonProbe(PointerButtonProbe probe) noexcept;

OFXGRIP_NAMESPACE_END
