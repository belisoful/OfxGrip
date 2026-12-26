// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  WinTestHost.hpp
	@brief The main window of a host, for the tests of the Windows window and view. It is visible to
	       the system and lies outside every screen.
*/
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

class WinTestHost {
public:
	WinTestHost()
	: window_(CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"Host", WS_POPUP, -30000, -30000, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr))
	{
		ShowWindow(window_, SW_SHOWNOACTIVATE);
	}
	~WinTestHost() { DestroyWindow(window_); }
	WinTestHost(const WinTestHost&) = delete;
	WinTestHost& operator=(const WinTestHost&) = delete;

	HWND window() const noexcept { return window_; }

	/*! Handles every message that waits, as the host's loop does. */
	static void runMessages()
	{
		MSG message{};
		while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
			TranslateMessage(&message);
			DispatchMessageW(&message);
		}
	}

private:
	HWND window_;
};
