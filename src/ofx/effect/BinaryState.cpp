// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "BinaryState.hpp"

#include <ofxgrip/core/NativeWindow.hpp>
#include <ofxgrip/gpu/KernelEngine.hpp>
#if defined(OFXGRIP_HAS_OPENCL)
#include <ofxgrip/gpu/OpenCLBackend.hpp>
#endif

#include <atomic>

OFXGRIP_NAMESPACE_BEGIN

namespace {

std::atomic<int> loadedPlugins{0};

}  // namespace

void pluginLoaded() noexcept
{
	if (loadedPlugins.fetch_add(1) == 0) {
		resumeWindowPlatform();
	}
}

void pluginAbandoned() noexcept
{
	loadedPlugins.fetch_sub(1);
}

bool pluginUnloaded()
{
	if (loadedPlugins.fetch_sub(1) != 1) {
		return false;
	}
	releaseWindowPlatform();
	KernelEngine::shared().releaseDeviceState();
#if defined(OFXGRIP_HAS_OPENCL)
	opencl::OpenCLContext::releaseAll();
#endif
	return true;
}

OFXGRIP_NAMESPACE_END
