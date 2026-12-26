// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/interact/PointerButtons.hpp>

#include <atomic>

#if defined(__APPLE__)
#include <CoreGraphics/CoreGraphics.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

OFXGRIP_NAMESPACE_BEGIN

namespace {

std::atomic<PointerButtonProbe>& probeOverride() noexcept
{
	static std::atomic<PointerButtonProbe> probe{nullptr};
	return probe;
}

bool systemSecondaryButtonDown() noexcept
{
#if defined(__APPLE__)
	return CGEventSourceButtonState(kCGEventSourceStateCombinedSessionState, kCGMouseButtonRight);
#elif defined(_WIN32)
	// GetKeyState reads the button as of the message the host's thread is handling, so a click
	// released before the host calls the overlay still reads as down. GetAsyncKeyState covers a
	// host that calls from another thread; it reads the physical buttons, and a swap makes the
	// left one secondary.
	if ((static_cast<unsigned short>(GetKeyState(VK_RBUTTON)) & 0x8000u) != 0) {
		return true;
	}
	const int button = GetSystemMetrics(SM_SWAPBUTTON) != 0 ? VK_LBUTTON : VK_RBUTTON;
	return (static_cast<unsigned short>(GetAsyncKeyState(button)) & 0x8000u) != 0;
#else
	return false;
#endif
}

}  // namespace

bool secondaryPointerButtonDown() noexcept
{
	if (PointerButtonProbe probe = probeOverride().load()) {
		return probe();
	}
	return systemSecondaryButtonDown();
}

void setSecondaryPointerButtonProbe(PointerButtonProbe probe) noexcept
{
	probeOverride().store(probe);
}

OFXGRIP_NAMESPACE_END
