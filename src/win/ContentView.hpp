// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ContentView.hpp
	@brief The parts of the Windows view that the tool window and the tests use.

	Introduced in OfxGrip 0.5.0.
*/
#pragma once

#include "WindowThread.hpp"

#include <ofxgrip/core/ViewContent.hpp>

#include <vector>

OFXGRIP_NAMESPACE_BEGIN

namespace win {

/*! Tells a view that its parent changed. Windows sends a child no message for it. */
void viewParentChanged(HWND view) noexcept;

/*! A popup menu with the rows. The command of a row is its index plus one. */
HMENU makeViewMenu(const std::vector<ViewMenuItem>& rows);

}  // namespace win

OFXGRIP_NAMESPACE_END
