// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/NativeWindow.hpp>

#include <atomic>
#include <utility>

#if defined(__APPLE__)
#include <pthread.h>
#endif

OFXGRIP_NAMESPACE_BEGIN

#if defined(__APPLE__)
// Defined by the Mac platform module (src/mac/PanelWindow.mm).
std::unique_ptr<NativeWindow> makePanelWindow(const WindowRequest& request, std::function<void()> closed);
NativeView retainPanelView(void* view);
#endif

namespace {

std::atomic<NativeWindowFactory> gFactory{nullptr};

bool usable(const WindowSize& size) noexcept
{
	return size.width > 0 && size.height > 0;
}

}  // namespace

NativeView retainNativeView(void* view)
{
	if (view == nullptr) {
		return nullptr;
	}
#if defined(__APPLE__)
	return retainPanelView(view);
#else
	return NativeView(view, [](void*) {});
#endif
}

void setNativeWindowFactory(NativeWindowFactory factory) noexcept
{
	gFactory.store(factory);
}

bool isWindowThread() noexcept
{
#if defined(__APPLE__)
	return pthread_main_np() != 0;
#else
	return true;
#endif
}

std::unique_ptr<NativeWindow> makeNativeWindow(const WindowRequest& request, std::function<void()> closed)
{
	if (!usable(request.size) || (request.maximumSize && !usable(*request.maximumSize)) || !isWindowThread()) {
		return nullptr;
	}
	if (NativeWindowFactory factory = gFactory.load()) {
		return factory(request, std::move(closed));
	}
#if defined(__APPLE__)
	return makePanelWindow(request, std::move(closed));
#else
	return nullptr;
#endif
}

OFXGRIP_NAMESPACE_END
