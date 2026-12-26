// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  WindowProbeNone.cpp
	@brief The window probe off the Mac. On Windows it logs the thread of the click, the thread
	       windows belong to, and the process's first thread. Elsewhere it logs that no probe exists.

	Introduced in OfxGrip 0.5.0.
*/
#include "WindowProbe.hpp"

#include <ofxgrip/core/NativeWindow.hpp>
#if defined(_WIN32)
#include "../../src/win/WindowThread.hpp"
#endif

#include <string>
#include <utility>

namespace hostdump {

struct WindowProbe {
	WindowProbeHooks hooks;
};

bool isMainThread()
{
#if defined(_WIN32)
	return ofxgrip::isWindowThread();
#else
	return false;
#endif
}

WindowProbe* windowProbeCreate(WindowProbeHooks hooks)
{
	return new WindowProbe{std::move(hooks)};
}

void windowProbeOpen(WindowProbe* probe)
{
	if (probe->hooks.log) {
#if defined(_WIN32)
		probe->hooks.log("window probe: this thread " + std::to_string(GetCurrentThreadId()) + ", window thread " + std::to_string(ofxgrip::win::windowThreadId()) + ", first thread " +
		                 std::to_string(ofxgrip::win::firstThreadId()) + ", main window " + (ofxgrip::win::hostMainWindow() != nullptr ? "found" : "missing"));
#else
		probe->hooks.log("window probe: none on this platform");
#endif
	}
}

void windowProbeDestroy(WindowProbe* probe)
{
	delete probe;
}

}  // namespace hostdump
