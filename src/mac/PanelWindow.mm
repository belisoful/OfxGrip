// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Mac window: a floating NSPanel inside the host's process. This module defines no
// Objective-C class, so the panel's closing arrives through a notification block.
#include <ofxgrip/core/MediaView.hpp>
#include <ofxgrip/core/NativeWindow.hpp>
#include <ofxgrip/core/ViewContent.hpp>

#import <AppKit/AppKit.h>

#include <algorithm>
#include <atomic>
#include <utility>

#if !__has_feature(objc_arc)
#error "src/mac is compiled with -fobjc-arc"
#endif

/*! What `OGContentView` (src/mac/ContentView.mm) and `OGMediaView` (src/mac/MediaView.mm) answer.
    Each class is found by its prefixed name. */
@interface NSView (OfxGripContent)
- (void)ofxgripAdoptContent:(const void*)content;
- (void)ofxgripShowSource:(const void*)source;
@end

OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! Runs a block now on the main thread, and soon after from any other. */
void onMainThread(dispatch_block_t block)
{
	if (NSThread.isMainThread) {
		block();
	} else {
		dispatch_async(dispatch_get_main_queue(), block);
	}
}

/*! The title as a string, empty when the text is not UTF-8. */
NSString* panelTitle(const std::string& text)
{
	NSString* title = [NSString stringWithUTF8String:text.c_str()];
	return title != nil ? title : @"";
}

/*! What the panel's notification block shares with the window. Main thread only, but for
    `detached`, which the window's destructor sets before it leaves its thread. */
struct PanelState {
	std::function<void()> closed;
	std::atomic<bool> detached{false};
	bool closedByUser{false};
};

class PanelWindow final : public NativeWindow {
public:
	PanelWindow(const WindowRequest& request, std::function<void()> closed) : state_(std::make_shared<PanelState>())
	{
		state_->closed = std::move(closed);
		NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskUtilityWindow;
		if (request.maximumSize) {
			style |= NSWindowStyleMaskResizable;
		}
		panel_ = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, request.size.width, request.size.height)
		                                    styleMask:style
		                                      backing:NSBackingStoreBuffered
		                                        defer:YES];
		panel_.title = panelTitle(request.title);
		panel_.releasedWhenClosed = NO;
		// A plain window falls behind Resolve's main window (Docs/Parity.md section 5).
		panel_.floatingPanel = YES;
		panel_.hidesOnDeactivate = NO;
		// The host's keyboard shortcuts keep working until a view that needs the keyboard is clicked.
		panel_.becomesKeyOnlyIfNeeded = YES;
		panel_.collectionBehavior = NSWindowCollectionBehaviorFullScreenAuxiliary;
		if (request.maximumSize) {
			setLimits(request.size, *request.maximumSize);
		}
		std::shared_ptr<PanelState> state = state_;
		observer_ = [NSNotificationCenter.defaultCenter addObserverForName:NSWindowWillCloseNotification
		                                                            object:panel_
		                                                             queue:nil
		                                                        usingBlock:^(NSNotification* notification) {
			if (state->detached || state->closedByUser) {
				return;
			}
			state->closedByUser = true;
			// AppKit is still closing the panel, and the handler may drop the last other reference.
			NSWindow* closing = notification.object;
			dispatch_async(dispatch_get_main_queue(), ^{
				(void)closing;
			});
			const std::function<void()> handler = std::move(state->closed);
			state->closed = nullptr;
			if (handler) {
				handler();
			}
		}];
	}

	~PanelWindow() override
	{
		state_->detached = true;
		NSPanel* panel = panel_;
		id observer = observer_;
		std::shared_ptr<PanelState> state = state_;
		onMainThread(^{
			[NSNotificationCenter.defaultCenter removeObserver:observer];
			for (NSView* view in [panel.contentView.subviews copy]) {
				[view removeFromSuperview];
			}
			if (!state->closedByUser) {
				[panel close];
			}
		});
	}

	void show() override
	{
		if (!panel_.visible) {
			center();
		}
		[panel_ orderFrontRegardless];
	}

	void resize(const WindowSize& size, const std::optional<WindowSize>& maximumSize) override
	{
		NSSize inner = NSMakeSize(size.width, size.height);
		if (maximumSize) {
			panel_.styleMask |= NSWindowStyleMaskResizable;
			setLimits(size, *maximumSize);
			const NSSize now = panel_.contentView.frame.size;
			inner.width = std::clamp(now.width, panel_.contentMinSize.width, panel_.contentMaxSize.width);
			inner.height = std::clamp(now.height, panel_.contentMinSize.height, panel_.contentMaxSize.height);
		} else {
			panel_.styleMask &= ~NSWindowStyleMaskResizable;
			setLimits(size, size);
		}
		const NSRect old = panel_.frame;
		NSRect frame = [panel_ frameRectForContentRect:NSMakeRect(0, 0, inner.width, inner.height)];
		frame.origin = NSMakePoint(NSMinX(old), NSMaxY(old) - NSHeight(frame));
		[panel_ setFrame:frame display:YES];
	}

	void* parentView() const noexcept override { return (__bridge void*)panel_.contentView; }

	void setContent(NativeView view) override
	{
		NSView* parent = panel_.contentView;
		NSView* next = (__bridge NSView*)view.get();
		for (NSView* old in [parent.subviews copy]) {
			if (old != next) {
				[old removeFromSuperview];
			}
		}
		if (next == nil) {
			return;
		}
		next.frame = parent.bounds;
		next.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
		if (next.superview != parent) {
			[parent addSubview:next];
		}
	}

private:
	/*! A maximum below the minimum rises to it. */
	void setLimits(const WindowSize& least, const WindowSize& most)
	{
		panel_.contentMinSize = NSMakeSize(least.width, least.height);
		panel_.contentMaxSize = NSMakeSize(std::max(most.width, least.width), std::max(most.height, least.height));
	}

	/*! Over the host's main window, or in the middle of the screen without one. */
	void center()
	{
		NSWindow* host = NSApp.mainWindow;
		if (host == nil) {
			[panel_ center];
			return;
		}
		const NSRect over = host.frame;
		const NSSize size = panel_.frame.size;
		[panel_ setFrameOrigin:NSMakePoint(NSMidX(over) - size.width / 2, NSMidY(over) - size.height / 2)];
	}

	std::shared_ptr<PanelState> state_;
	NSPanel* panel_{nil};
	id observer_{nil};
};

}  // namespace

NativeView retainPanelView(void* view)
{
	return NativeView(const_cast<void*>(CFRetain(view)), [](void* held) {
		onMainThread(^{
			CFRelease(held);
		});
	});
}

NativeView makeAppKitView(const std::string& className, const std::shared_ptr<ViewContent>& content, const WindowSize& size)
{
	Class viewClass = NSClassFromString([NSString stringWithUTF8String:className.c_str()]);
	if (![viewClass instancesRespondToSelector:@selector(ofxgripAdoptContent:)]) {
		return nullptr;
	}
	NSView* view = [[viewClass alloc] initWithFrame:NSMakeRect(0, 0, size.width, size.height)];
	[view ofxgripAdoptContent:&content];
	return retainPanelView((__bridge void*)view);
}

NativeView makeAppKitMediaView(const std::string& className, const MediaSource& source, const WindowSize& size)
{
	Class viewClass = NSClassFromString([NSString stringWithUTF8String:className.c_str()]);
	if (![viewClass instancesRespondToSelector:@selector(ofxgripShowSource:)]) {
		return nullptr;
	}
	NSView* view = [[viewClass alloc] initWithFrame:NSMakeRect(0, 0, size.width, size.height)];
	[view ofxgripShowSource:&source];
	return retainPanelView((__bridge void*)view);
}

bool setAppKitMediaSource(void* view, const MediaSource& source)
{
	NSView* target = (__bridge NSView*)view;
	if (![target respondsToSelector:@selector(ofxgripShowSource:)]) {
		return false;
	}
	[target ofxgripShowSource:&source];
	return true;
}

std::unique_ptr<NativeWindow> makePanelWindow(const WindowRequest& request, std::function<void()> closed)
{
	// A command-line host has no application object, and AppKit cannot open a window without one.
	if (NSApp == nil) {
		return nullptr;
	}
	return std::make_unique<PanelWindow>(request, std::move(closed));
}

OFXGRIP_NAMESPACE_END
