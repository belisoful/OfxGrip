// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  BinaryState.hpp
	@brief What every plug-in of one binary shares between its load and unload actions.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

OFXGRIP_NAMESPACE_BEGIN

/*! Counts a plug-in that finished its load action. */
void pluginLoaded() noexcept;
/*! Counts a plug-in out without touching a GPU driver, for a host that skipped the unload action. */
void pluginAbandoned() noexcept;
/*! Counts a plug-in out at its unload action. The last one lets go of every device, context, and
    compiled program the binary's backends hold, and the call returns true.
    @discussion The unload action is the last call before the host unloads the binary, and the only
    safe place for it: a static destructor runs while the operating system unloads the binary, and a
    GPU driver called there can wait forever. */
bool pluginUnloaded();

OFXGRIP_NAMESPACE_END
