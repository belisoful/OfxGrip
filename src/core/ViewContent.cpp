// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ViewContent.hpp>

#if defined(__APPLE__)
#include <ofxgrip/core/MacClassNames.hpp>
#endif

OFXGRIP_NAMESPACE_BEGIN

#if defined(__APPLE__)
// Defined by the Mac platform module (src/mac/PanelWindow.mm).
NativeView makeAppKitView(const std::string& className, const std::shared_ptr<ViewContent>& content, const WindowSize& size);
#elif defined(_WIN32)
// Defined by the Windows platform sources (src/win/ContentView.cpp).
NativeView makeWin32ContentView(const std::shared_ptr<ViewContent>& content, const WindowSize& size);
#endif

NativeView makeContentView(const std::shared_ptr<ViewContent>& content, const WindowSize& size)
{
	if (content == nullptr || !isWindowThread()) {
		return nullptr;
	}
#if defined(__APPLE__)
	return makeAppKitView(macClassName("OGContentView"), content, size);
#elif defined(_WIN32)
	return makeWin32ContentView(content, size);
#else
	(void)size;
	return nullptr;
#endif
}

void ViewContent::setSize(const WindowSize& size)
{
	if (size == size_) {
		return;
	}
	size_ = size;
	redraw();
}

OFXGRIP_NAMESPACE_END
