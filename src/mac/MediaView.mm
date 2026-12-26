// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Mac view that shows a MediaSource. The one class here compiles into each bundle under the
// bundle's prefix, because every bundle in a host shares one Objective-C class table.
//
// WebKit and AVKit load when a view first needs them. A linked framework would load into the host
// with every plug-in, and few plug-ins show media.
#include "OfxGripClassNames.h"

#include <ofxgrip/core/MediaView.hpp>

#import <AVFoundation/AVFoundation.h>
#import <AVKit/AVKit.h>
#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>

#include <algorithm>

#if !__has_feature(objc_arc)
#error "A Mac class source is compiled with -fobjc-arc"
#endif

using namespace ofxgrip;

namespace {

NSString* string(const std::string& utf8)
{
	NSString* text = [NSString stringWithUTF8String:utf8.c_str()];
	return text != nil ? text : @"";
}

/*! A class of a system framework, which this loads when the process has not. */
Class frameworkClass(NSString* framework, NSString* name)
{
	Class found = NSClassFromString(name);
	if (found == nil) {
		[[NSBundle bundleWithPath:[NSString stringWithFormat:@"/System/Library/Frameworks/%@.framework", framework]] load];
		found = NSClassFromString(name);
	}
	return found;
}

}  // namespace

@interface OGMediaView : NSView <WKNavigationDelegate>
@end

@implementation OGMediaView {
	MediaSource _source;
	WKWebView* _page;
	AVPlayerView* _player;
	AVPlayerLooper* _looper;
	NSTextField* _notice;
	/*! The page has shown something, so a refused link leaves it in place. */
	BOOL _committed;
}

/*! Takes a `const MediaSource*`. `makeAppKitMediaView` and `setAppKitMediaSource` call it by name. */
- (void)ofxgripShowSource:(const void*)source
{
	const MediaSource& next = *static_cast<const MediaSource*>(source);
	if (next == _source) {
		return;
	}
	_source = next;
	if (self.window != nil) {
		[self load];
	}
}

- (void)viewDidMoveToWindow
{
	[super viewDidMoveToWindow];
	if (self.window != nil) {
		[self load];
	} else {
		[self unload];
	}
}

- (void)load
{
	[self unload];
	const MediaRoute route = mediaRouteFor(_source);
	if (route == MediaRoute::Nothing) {
		return;
	}
	NSURL* url = route == MediaRoute::Blocked ? nil : [NSURL URLWithString:string(_source.url)];
	if (url == nil) {
		[self showBlocked:string(_source.url)];
	} else if (route == MediaRoute::Movie) {
		[self playMovie:url];
	} else {
		[self openPage:url];
	}
}

- (void)unload
{
	_page.navigationDelegate = nil;
	[_page stopLoading];
	[_page removeFromSuperview];
	_page = nil;
	[_looper disableLooping];
	_looper = nil;
	[_player.player pause];
	_player.player = nil;
	[_player removeFromSuperview];
	_player = nil;
	[_notice removeFromSuperview];
	_notice = nil;
	_committed = NO;
}

- (void)fillWith:(NSView*)view
{
	view.frame = self.bounds;
	view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
	[self addSubview:view];
}

- (void)showNotice:(NSString*)text
{
	[self unload];
	_notice = [NSTextField wrappingLabelWithString:text];
	_notice.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
	_notice.textColor = NSColor.secondaryLabelColor;
	_notice.alignment = NSTextAlignmentCenter;
	const CGFloat width = std::max(0.0, self.bounds.size.width - 20);
	const CGFloat height = std::min(self.bounds.size.height, [_notice sizeThatFits:NSMakeSize(width, CGFLOAT_MAX)].height);
	_notice.frame = NSMakeRect(10, (self.bounds.size.height - height) / 2, width, height);
	_notice.autoresizingMask = NSViewWidthSizable | NSViewMinYMargin | NSViewMaxYMargin;
	[self addSubview:_notice];
}

- (void)showBlocked:(NSString*)url
{
	[self showNotice:[@"This address is not allowed:\n" stringByAppendingString:url]];
}

- (void)playMovie:(NSURL*)url
{
	Class viewClass = frameworkClass(@"AVKit", @"AVPlayerView");
	AVPlayerItem* item = [frameworkClass(@"AVFoundation", @"AVPlayerItem") playerItemWithURL:url];
	AVQueuePlayer* player = [[frameworkClass(@"AVFoundation", @"AVQueuePlayer") alloc] init];
	if (viewClass == nil || item == nil || player == nil) {
		[self showNotice:@"This system cannot play the video."];
		return;
	}
	_player = [[viewClass alloc] initWithFrame:self.bounds];
	_player.controlsStyle = AVPlayerViewControlsStyleInline;
	if (_source.loop) {
		_looper = [frameworkClass(@"AVFoundation", @"AVPlayerLooper") playerLooperWithPlayer:player templateItem:item];
	} else {
		[player insertItem:item afterItem:nil];
		// A queue drops an item at its end, and the viewer could not play it again.
		player.actionAtItemEnd = AVPlayerActionAtItemEndPause;
	}
	_player.player = player;
	[self fillWith:_player];
	if (_source.autoplay) {
		[player play];
	}
}

- (void)openPage:(NSURL*)url
{
	Class viewClass = frameworkClass(@"WebKit", @"WKWebView");
	if (viewClass == nil) {
		[self showNotice:@"This system cannot show the page."];
		return;
	}
	WKWebViewConfiguration* configuration = [[frameworkClass(@"WebKit", @"WKWebViewConfiguration") alloc] init];
	configuration.websiteDataStore = [frameworkClass(@"WebKit", @"WKWebsiteDataStore") nonPersistentDataStore];
	_page = [[viewClass alloc] initWithFrame:self.bounds configuration:configuration];
	_page.navigationDelegate = self;
	[self fillWith:_page];
	if (url.fileURL) {
		[_page loadFileURL:url allowingReadAccessToURL:url.URLByDeletingLastPathComponent];
	} else {
		NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:url];
		const char* bundle = [NSBundle bundleForClass:self.class].bundleIdentifier.UTF8String;
		if (const std::string referrer = mediaReferrerFor(_source, bundle != nullptr ? bundle : ""); !referrer.empty()) {
			[request setValue:string(referrer) forHTTPHeaderField:@"Referer"];
		}
		[_page loadRequest:request];
	}
}

// ---- WKNavigationDelegate ----

- (void)webView:(WKWebView*)webView decidePolicyForNavigationAction:(WKNavigationAction*)action decisionHandler:(void (^)(WKNavigationActionPolicy))decide
{
	(void)webView;
	NSURL* url = action.request.URL;
	const char* text = url.absoluteString.UTF8String;
	if (text != nullptr && mediaNavigationAllowed(_source, text)) {
		decide(WKNavigationActionPolicyAllow);
		return;
	}
	decide(WKNavigationActionPolicyCancel);
	if (!_committed && action.targetFrame.mainFrame) {
		[self showBlocked:url.absoluteString != nil ? url.absoluteString : @""];
	}
}

- (void)webView:(WKWebView*)webView didCommitNavigation:(WKNavigation*)navigation
{
	(void)webView;
	(void)navigation;
	_committed = YES;
}

- (void)webView:(WKWebView*)webView didFailProvisionalNavigation:(WKNavigation*)navigation withError:(NSError*)error
{
	(void)webView;
	(void)navigation;
	if (!_committed && error.code != NSURLErrorCancelled) {
		[self showNotice:error.localizedDescription];
	}
}

@end
