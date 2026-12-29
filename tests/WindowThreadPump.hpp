// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  WindowThreadPump.hpp
	@brief Runs the work posted to the window thread (`postToWindowThread`) in a test on the main thread.
*/
#pragma once

#include <chrono>
#include <thread>

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ofxgrip::testing {

/*! Pumps until the condition holds or the time is up. Answers the last look, and looks no more once it held. */
template <typename Condition>
bool pumpWindowThreadUntil(Condition condition, std::chrono::milliseconds limit = std::chrono::seconds(10))
{
	const auto deadline = std::chrono::steady_clock::now() + limit;
	bool holds = condition();
	while (!holds && std::chrono::steady_clock::now() < deadline) {
#if defined(__APPLE__)
		CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, false);
#elif defined(_WIN32)
		MSG message;
		while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
			DispatchMessageW(&message);
		}
#endif
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
		holds = condition();
	}
	return holds;
}

}  // namespace ofxgrip::testing
