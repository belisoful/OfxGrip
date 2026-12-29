// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/NativeWindow.hpp>

#include <atomic>
#include <utility>

#if defined(__APPLE__)
#include <dispatch/dispatch.h>
#include <pthread.h>
#endif

OFXGRIP_NAMESPACE_BEGIN

void NativeWindow::resize(const WindowSize&, const std::optional<WindowSize>&) {}

#if defined(__APPLE__)
// Defined by the Mac platform module (src/mac/PanelWindow.mm).
std::unique_ptr<NativeWindow> makePanelWindow(const WindowRequest& request, std::function<void()> closed);
NativeView retainPanelView(void* view);
#elif defined(_WIN32)
// Defined by the Windows platform sources (src/win/ToolWindow.cpp and WindowThread.cpp).
std::unique_ptr<NativeWindow> makeToolWindow(const WindowRequest& request, std::function<void()> closed);
bool isToolWindowThread() noexcept;
bool postToToolWindowThread(std::function<void()> work);
void releaseToolWindows() noexcept;
void resumeToolWindows() noexcept;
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
#elif defined(_WIN32)
	return isToolWindowThread();
#else
	return true;
#endif
}

bool postToWindowThread(std::function<void()> work)
{
	if (!work) {
		return false;
	}
#if defined(__APPLE__)
	auto held = std::make_unique<std::function<void()>>(std::move(work));
	dispatch_async_f(dispatch_get_main_queue(), held.release(), [](void* context) {
		const std::unique_ptr<std::function<void()>> run(static_cast<std::function<void()>*>(context));
		(*run)();
	});
	return true;
#elif defined(_WIN32)
	return postToToolWindowThread(std::move(work));
#else
	return false;
#endif
}

void releaseWindowPlatform() noexcept
{
#if defined(_WIN32)
	releaseToolWindows();
#endif
}

void resumeWindowPlatform() noexcept
{
#if defined(_WIN32)
	resumeToolWindows();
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
#elif defined(_WIN32)
	return makeToolWindow(request, std::move(closed));
#else
	return nullptr;
#endif
}

OFXGRIP_NAMESPACE_END
