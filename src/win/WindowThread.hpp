// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  WindowThread.hpp
	@brief The thread the plug-in's windows live on in a Windows host, the work posted to it, and the
	       window classes of this binary.

	Introduced in OfxGrip 0.5.0. The host keeps running after it unloads a plug-in, and a window or a
	window class left behind would then call code that is gone. `releaseToolWindows` removes both, or
	keeps the binary in memory when it cannot.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <functional>
#include <string>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

OFXGRIP_NAMESPACE_BEGIN

namespace win {

/*! The module this code is linked into: the plug-in's binary, or a test program. */
HINSTANCE thisModule() noexcept;

/*! The host's largest visible top-level window that no other window owns. Null in a process
    without a user interface. */
HWND hostMainWindow() noexcept;

/*! The process's first thread. 0 when it is unknown. */
DWORD firstThreadId() noexcept;

/*! The thread that owns the host's main window, kept once found. 0 until then. */
DWORD hostThreadId() noexcept;

/*! `hostThreadId`, or the first thread until the host has a main window. */
DWORD windowThreadId() noexcept;

/*! The hidden window that receives posted work, made at the first call. It is also the parent of a
    view that is in no window. Null off the window thread. */
HWND serviceWindow() noexcept;

/*! A window class of this binary, registered at its first use. The name holds the module's address,
    so two bundles in one host never share a class. Null when the system refuses it. */
LPCWSTR windowClass(const wchar_t* name, WNDPROC procedure, UINT style) noexcept;

/*! Adds a function that `releaseToolWindows` runs on the window thread, for state a drawing library
    holds. */
void onWindowRelease(void (*release)()) noexcept;

/*! Pixels in a point (1/96 inch) for a window. */
double pixelsPerPoint(HWND window) noexcept;

/*! UTF-8 as UTF-16. */
std::wstring wide(const std::string& utf8);

}  // namespace win

// What src/core/NativeWindow.cpp calls on Windows.
bool isToolWindowThread() noexcept;
bool postToToolWindowThread(std::function<void()> work);
void releaseToolWindows() noexcept;
void resumeToolWindows() noexcept;

OFXGRIP_NAMESPACE_END
