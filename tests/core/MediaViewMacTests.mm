// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Mac media view in a window that never comes on screen. This program compiles the class
// without a prefix. No test reaches the network.
#include <ofxgrip/core/MediaView.hpp>
#include <ofxgrip/core/ViewContent.hpp>

#import <AVKit/AVKit.h>
#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>

#include <gtest/gtest.h>

using namespace ofxgrip;

@interface OGFakeFrame : NSObject
@property (nonatomic, getter=isMainFrame) BOOL mainFrame;
@end
@implementation OGFakeFrame
@end

@interface OGFakeNavigation : NSObject
@property (nonatomic) NSURLRequest* request;
@property (nonatomic) OGFakeFrame* targetFrame;
@end
@implementation OGFakeNavigation
@end

namespace {

class MediaViewTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		[NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
		window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 320, 200) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:YES];
		window.releasedWhenClosed = NO;
	}
	void TearDown() override { [view removeFromSuperview]; }
	void show(const MediaSource& source)
	{
		held = makeMediaView(source, {320, 200});
		view = (__bridge NSView*)held.get();
		ASSERT_NE(view, nil);
		EXPECT_EQ(view.subviews.count, 0u);
		[window.contentView addSubview:view];
	}
	NSView* shown() const { return view.subviews.count == 1 ? view.subviews.firstObject : nil; }
	NSString* notice() const { return [shown() isKindOfClass:NSTextField.class] ? static_cast<NSTextField*>(shown()).stringValue : nil; }
	bool navigates(NSString* url, bool mainFrame)
	{
		OGFakeNavigation* action = [[OGFakeNavigation alloc] init];
		action.request = [NSURLRequest requestWithURL:[NSURL URLWithString:url]];
		action.targetFrame = [[OGFakeFrame alloc] init];
		action.targetFrame.mainFrame = mainFrame;
		__block int answers = 0;
		__block bool allowed = false;
		[static_cast<id<WKNavigationDelegate>>(view) webView:(WKWebView*)shown() decidePolicyForNavigationAction:(WKNavigationAction*)action decisionHandler:^(WKNavigationActionPolicy policy) {
			++answers;
			allowed = policy == WKNavigationActionPolicyAllow;
		}];
		EXPECT_EQ(answers, 1);
		return allowed;
	}

	NSWindow* window{nil};
	NativeView held;
	NSView* view{nil};
};

MediaSource localPage()
{
	return MediaSource::page("file:///nonexistent/ofxgrip/index.html");
}

}  // namespace

TEST_F(MediaViewTest, ABlockedAddressShowsANotice)
{
	MediaSource source = MediaSource::video("https://example.com/<b>");
	show(source);
	EXPECT_TRUE([notice() containsString:@"https://example.com/<b>"]);
	EXPECT_TRUE(NSContainsRect(view.bounds, shown().frame));
	source.url.clear();
	EXPECT_TRUE(setMediaSource(held, source));
	EXPECT_EQ(view.subviews.count, 0u);
}

TEST_F(MediaViewTest, AMovieStopsWhenTheViewLeavesItsWindow)
{
	MediaSource source = MediaSource::video("file:///nonexistent/ofxgrip/clip.mov");
	source.autoplay = true;
	source.loop = true;
	show(source);
	ASSERT_TRUE([shown() isKindOfClass:NSClassFromString(@"AVPlayerView")]);
	AVPlayer* player = static_cast<AVPlayerView*>(shown()).player;
	ASSERT_NE(player, nil);
	EXPECT_NE(player.rate, 0);
	[view removeFromSuperview];
	EXPECT_EQ(player.rate, 0);
	EXPECT_EQ(view.subviews.count, 0u);
}

TEST_F(MediaViewTest, APageKeepsItsDataApartAndDoesNotLoadTwice)
{
	const MediaSource source = localPage();
	show(source);
	ASSERT_TRUE([shown() isKindOfClass:NSClassFromString(@"WKWebView")]);
	NSView* const first = shown();
	EXPECT_FALSE(static_cast<WKWebView*>(first).configuration.websiteDataStore.persistent);
	EXPECT_TRUE(setMediaSource(held, source));
	EXPECT_EQ(shown(), first);
}

TEST_F(MediaViewTest, ARefusedNavigationShowsANoticeUntilThePageHasContent)
{
	show(localPage());
	NSView* const page = shown();
	EXPECT_TRUE(navigates(@"https://example.com/", true));
	EXPECT_FALSE(navigates(@"mailto:a@example.com", false));
	EXPECT_EQ(shown(), page);
	[static_cast<id<WKNavigationDelegate>>(view) webView:(WKWebView*)page didCommitNavigation:nil];
	EXPECT_FALSE(navigates(@"mailto:a@example.com", true));
	EXPECT_EQ(shown(), page);
	setMediaSource(held, MediaSource::page("file:///nonexistent/ofxgrip/two.html"));
	EXPECT_FALSE(navigates(@"mailto:a@example.com", true));
	EXPECT_TRUE([notice() containsString:@"mailto:a@example.com"]);
}

TEST_F(MediaViewTest, AContentViewTakesNoSource)
{
	class Empty final : public ViewContent {
		void draw(DrawKit&) override {}
	};
	const NativeView other = makeContentView(std::make_shared<Empty>(), {10, 10});
	ASSERT_NE(other, nullptr);
	EXPECT_FALSE(setMediaSource(other, localPage()));
}
