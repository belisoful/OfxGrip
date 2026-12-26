// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  WindowProbe.hpp
	@brief HostDump's window probe: a native panel and window opened from an OpenFX action.

	The probe answers three questions the plug-in window's design depends on (Parity.md section
	5): which actions arrive on the host's main thread, whether a panel stays above the host
	window, and how the panel closes when the instance is destroyed. It logs the stacking order
	whenever it changes and writes a parameter from the panel inside an edit block.

	Introduced in OfxGrip 0.5.0.
*/
#pragma once

#include <functional>
#include <string>

namespace hostdump {

/*! What the probe calls back into the effect. Both run on the main thread. */
struct WindowProbeHooks {
	std::function<void(const std::string&)> log;
	/*! Writes a parameter from outside any action and returns the result line. */
	std::function<std::string()> writeParameter;
};

/*! The opaque probe; one per instance. */
struct WindowProbe;

/*! Returns true on the process's main thread. On Windows, on the thread windows belong to.
    Always false elsewhere. */
bool isMainThread();
/*! Creates a probe that shows nothing yet. */
WindowProbe* windowProbeCreate(WindowProbeHooks hooks);
/*! Opens the panel and the plain window, on the main thread; from another thread it dispatches. */
void windowProbeOpen(WindowProbe* probe);
/*! Detaches the hooks at once, then closes both windows on the main thread and frees the probe. */
void windowProbeDestroy(WindowProbe* probe);

}  // namespace hostdump
