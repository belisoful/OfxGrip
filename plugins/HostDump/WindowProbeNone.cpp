// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  WindowProbeNone.cpp
	@brief The window probe off the Mac: it logs that no probe exists. Windows and Linux probes
	       come with their window implementations.

	Introduced in OfxGrip 0.5.0.
*/
#include "WindowProbe.hpp"

#include <utility>

namespace hostdump {

struct WindowProbe {
	WindowProbeHooks hooks;
};

bool isMainThread()
{
	return false;
}

WindowProbe* windowProbeCreate(WindowProbeHooks hooks)
{
	return new WindowProbe{std::move(hooks)};
}

void windowProbeOpen(WindowProbe* probe)
{
	if (probe->hooks.log) {
		probe->hooks.log("window probe: none on this platform");
	}
}

void windowProbeDestroy(WindowProbe* probe)
{
	delete probe;
}

}  // namespace hostdump
