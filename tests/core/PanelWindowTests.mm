// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Mac panel, never put on screen: `show` needs a person's desktop and is checked in a live host.
#include <ofxgrip/core/NativeWindow.hpp>

#import <AppKit/AppKit.h>

#include <gtest/gtest.h>

#include <thread>

using namespace ofxgrip;

namespace {

class PanelWindowTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		[NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
	}

	static NSWindow* panelOf(const NativeWindow& window)
	{
		return ((__bridge NSView*)window.parentView()).window;
	}
	static NativeView wrap(NSView* view) { return retainNativeView((__bridge void*)view); }
	/*! Lets the blocks other threads sent to the main queue run. */
	static void drainMainQueue()
	{
		__block bool done = false;
		dispatch_async(dispatch_get_main_queue(), ^{
			done = true;
		});
		while (!done) {
			[NSRunLoop.mainRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
		}
	}
};

}  // namespace

TEST_F(PanelWindowTest, ThePanelFloatsAndStaysWhenTheHostIsInactive)
{
	const auto window = makeNativeWindow({"Curves", {320, 200}, std::nullopt}, nullptr);
	ASSERT_NE(window, nullptr);
	NSPanel* panel = (NSPanel*)panelOf(*window);
	ASSERT_TRUE([panel isKindOfClass:NSPanel.class]);
	EXPECT_TRUE(panel.floatingPanel);
	EXPECT_FALSE(panel.hidesOnDeactivate);
	EXPECT_TRUE(panel.becomesKeyOnlyIfNeeded);
	EXPECT_FALSE(panel.visible);
	EXPECT_TRUE([panel.title isEqualToString:@"Curves"]);
	EXPECT_EQ(panel.contentView.frame.size.width, 320);
	EXPECT_EQ(panel.contentView.frame.size.height, 200);
}

TEST_F(PanelWindowTest, OnlyAWindowWithAMaximumResizes)
{
	const auto fixed = makeNativeWindow({"", {320, 200}, std::nullopt}, nullptr);
	const auto ranged = makeNativeWindow({"", {320, 200}, WindowSize{640, 100}}, nullptr);
	ASSERT_TRUE(fixed && ranged);
	EXPECT_FALSE(panelOf(*fixed).styleMask & NSWindowStyleMaskResizable);
	NSWindow* panel = panelOf(*ranged);
	EXPECT_TRUE(panel.styleMask & NSWindowStyleMaskResizable);
	EXPECT_EQ(panel.contentMinSize.width, 320);
	EXPECT_EQ(panel.contentMaxSize.width, 640);
	// A maximum below the minimum rises to it.
	EXPECT_EQ(panel.contentMaxSize.height, 200);
}

TEST_F(PanelWindowTest, AnOpenWindowTakesOtherSizesFromItsUpperLeftCorner)
{
	const auto window = makeNativeWindow({"", {320, 200}, std::nullopt}, nullptr);
	ASSERT_NE(window, nullptr);
	NSWindow* panel = panelOf(*window);
	NSView* content = [[NSView alloc] initWithFrame:NSZeroRect];
	window->setContent(wrap(content));
	const NSRect first = panel.frame;

	window->resize({480, 320}, std::nullopt);
	EXPECT_EQ(content.frame.size.width, 480);
	EXPECT_EQ(content.frame.size.height, 320);
	EXPECT_EQ(NSMinX(panel.frame), NSMinX(first));
	EXPECT_EQ(NSMaxY(panel.frame), NSMaxY(first));
	EXPECT_FALSE(panel.styleMask & NSWindowStyleMaskResizable);

	// The size already lies between the limits, then below them, then above them.
	window->resize({100, 100}, WindowSize{600, 400});
	EXPECT_TRUE(panel.styleMask & NSWindowStyleMaskResizable);
	EXPECT_EQ(content.frame.size.width, 480);
	window->resize({500, 340}, WindowSize{600, 400});
	EXPECT_EQ(content.frame.size.width, 500);
	EXPECT_EQ(content.frame.size.height, 340);
	window->resize({100, 100}, WindowSize{300, 200});
	EXPECT_EQ(content.frame.size.width, 300);
	EXPECT_EQ(content.frame.size.height, 200);

	window->resize({320, 200}, std::nullopt);
	EXPECT_FALSE(panel.styleMask & NSWindowStyleMaskResizable);
	EXPECT_EQ(content.frame.size.width, 320);
}

TEST_F(PanelWindowTest, TheContentFillsTheWindowAndSwaps)
{
	const auto window = makeNativeWindow({"", {320, 200}, std::nullopt}, nullptr);
	ASSERT_NE(window, nullptr);
	NSView* first = [[NSView alloc] initWithFrame:NSZeroRect];
	NSView* second = [[NSView alloc] initWithFrame:NSZeroRect];
	window->setContent(wrap(first));
	EXPECT_EQ(first.superview, panelOf(*window).contentView);
	EXPECT_EQ(first.frame.size.width, 320);
	EXPECT_EQ(first.autoresizingMask, NSViewWidthSizable | NSViewHeightSizable);
	window->setContent(wrap(second));
	EXPECT_EQ(first.superview, nil);
	EXPECT_EQ(second.superview, panelOf(*window).contentView);
	window->setContent(nullptr);
	EXPECT_EQ(second.superview, nil);
}

TEST_F(PanelWindowTest, TheUsersCloseRunsTheHandlerOnceAndMayDestroyTheWindow)
{
	std::unique_ptr<NativeWindow> window;
	int closed = 0;
	window = makeNativeWindow({"", {320, 200}, std::nullopt}, [&] {
		++closed;
		window.reset();
	});
	ASSERT_NE(window, nullptr);
	NSView* content = [[NSView alloc] initWithFrame:NSZeroRect];
	window->setContent(wrap(content));
	@autoreleasepool {
		[panelOf(*window) performClose:nil];
		if (window != nullptr) {
			// A panel that is not on screen can ignore the close box.
			[panelOf(*window) close];
		}
	}
	drainMainQueue();
	EXPECT_EQ(closed, 1);
	EXPECT_EQ(window, nullptr);
	EXPECT_EQ(content.superview, nil);
}

TEST_F(PanelWindowTest, DestroyingTheWindowNeverRunsTheHandler)
{
	int closed = 0;
	__weak NSWindow* panel = nil;
	@autoreleasepool {
		auto window = makeNativeWindow({"", {320, 200}, std::nullopt}, [&] { ++closed; });
		ASSERT_NE(window, nullptr);
		panel = panelOf(*window);
		window.reset();
	}
	drainMainQueue();
	EXPECT_EQ(closed, 0);
	EXPECT_EQ(panel, nil);
}

TEST_F(PanelWindowTest, AnotherThreadMayDestroyTheWindow)
{
	int closed = 0;
	NSView* content = [[NSView alloc] initWithFrame:NSZeroRect];
	auto window = makeNativeWindow({"", {320, 200}, std::nullopt}, [&] { ++closed; });
	ASSERT_NE(window, nullptr);
	window->setContent(wrap(content));
	std::thread([moved = std::move(window)]() mutable { moved.reset(); }).join();
	drainMainQueue();
	EXPECT_EQ(content.superview, nil);
	EXPECT_EQ(closed, 0);
}

TEST_F(PanelWindowTest, NoWindowIsMadeOffTheMainThread)
{
	std::unique_ptr<NativeWindow> window;
	std::thread([&] { window = makeNativeWindow({"", {320, 200}, std::nullopt}, nullptr); }).join();
	EXPECT_EQ(window, nullptr);
}

TEST_F(PanelWindowTest, AWrappedViewIsHeldUntilTheLastCopyGoes)
{
	__weak NSView* watched = nil;
	NativeView held;
	@autoreleasepool {
		NSView* view = [[NSView alloc] initWithFrame:NSZeroRect];
		watched = view;
		held = wrap(view);
	}
	EXPECT_NE(watched, nil);
	@autoreleasepool {
		held.reset();
	}
	EXPECT_EQ(watched, nil);
}
