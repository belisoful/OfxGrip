// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  WindowProbe.mm
	@brief The Mac window probe: an NSPanel and an NSWindow opened inside the host process.

	Introduced in OfxGrip 0.5.0.
*/
#include "OfxGripClassNames.h"

#include "WindowProbe.hpp"

#import <Cocoa/Cocoa.h>

#include <mutex>
#include <pthread.h>
#include <sstream>
#include <unistd.h>

@interface OGWindowProbeController : NSObject <NSWindowDelegate>
- (instancetype)initWithHooks:(hostdump::WindowProbeHooks)hooks;
- (void)open;
- (void)detach;
- (void)closeAll;
@end

@implementation OGWindowProbeController {
	std::mutex _mutex;
	hostdump::WindowProbeHooks _hooks;
	bool _detached;
	bool _closing;
	NSPanel* _panel;
	NSWindow* _window;
	NSTimer* _timer;
	std::string _lastOrder;
}

- (instancetype)initWithHooks:(hostdump::WindowProbeHooks)hooks
{
	self = [super init];
	if (self) {
		_hooks = std::move(hooks);
	}
	return self;
}

- (void)log:(const std::string&)line
{
	std::lock_guard lock(_mutex);
	if (!_detached && _hooks.log) {
		_hooks.log("window probe: " + line);
	}
}

- (NSButton*)buttonTitled:(NSString*)title action:(SEL)action frame:(NSRect)frame
{
	NSButton* button = [NSButton buttonWithTitle:title target:self action:action];
	button.frame = frame;
	return button;
}

- (void)open
{
	if (_panel != nil || _window != nil) {
		[_panel orderFront:nil];
		[_window orderFront:nil];
		[self log:"open again: ordered both front"];
		return;
	}
	_panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(200, 400, 320, 140)
	                                    styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskUtilityWindow
	                                      backing:NSBackingStoreBuffered
	                                        defer:NO];
	_panel.title = @"OfxGrip probe panel";
	_panel.floatingPanel = YES;
	_panel.hidesOnDeactivate = NO;
	_panel.releasedWhenClosed = NO;
	_panel.delegate = self;
	[_panel.contentView addSubview:[self buttonTitled:@"Write probeDouble" action:@selector(writeParameter:) frame:NSMakeRect(20, 80, 280, 32)]];
	[_panel.contentView addSubview:[self buttonTitled:@"Log order" action:@selector(logOrderNow:) frame:NSMakeRect(20, 30, 280, 32)]];

	_window = [[NSWindow alloc] initWithContentRect:NSMakeRect(560, 400, 320, 140)
	                                      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
	                                        backing:NSBackingStoreBuffered
	                                          defer:NO];
	_window.title = @"OfxGrip probe window";
	_window.releasedWhenClosed = NO;
	_window.delegate = self;
	[_window.contentView addSubview:[self buttonTitled:@"Write probeDouble" action:@selector(writeParameter:) frame:NSMakeRect(20, 50, 280, 32)]];

	[_window makeKeyAndOrderFront:nil];
	[_panel orderFront:nil];
	std::ostringstream out;
	out << "opened panel level=" << _panel.level << " window level=" << _window.level << " appActive=" << NSApp.isActive << " appClass=" << NSStringFromClass([NSApp class]).UTF8String
	    << " hostMain=" << (NSApp.mainWindow ? NSApp.mainWindow.title.UTF8String : "<none>");
	[self log:out.str()];
	_timer = [NSTimer scheduledTimerWithTimeInterval:1.0 target:self selector:@selector(tick:) userInfo:nil repeats:YES];
	[self logOrder:false];
}

- (std::string)orderLine
{
	// CGWindowList orders every on-screen window front to back; numbers, layers, and owners
	// need no screen-recording permission.
	std::ostringstream out;
	out << "active=" << NSApp.isActive << " key=";
	NSWindow* key = NSApp.keyWindow;
	out << (key == nil ? "none" : key == _panel ? "panel" : key == _window ? "window" : "host");
	out << " order=";
	CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
	if (list == nullptr) {
		return out.str() + "<unavailable>";
	}
	const pid_t me = getpid();
	const NSInteger panelNumber = _panel.isVisible ? _panel.windowNumber : -1;
	const NSInteger windowNumber = _window.isVisible ? _window.windowNumber : -1;
	const NSInteger hostNumber = NSApp.mainWindow && NSApp.mainWindow != _window ? NSApp.mainWindow.windowNumber : -1;
	int shown = 0;
	for (NSDictionary* info in (__bridge NSArray*)list) {
		const NSInteger layer = [info[(__bridge NSString*)kCGWindowLayer] integerValue];
		if (layer >= 20) {
			continue;  // menu bar, dock, and overlays
		}
		const NSInteger number = [info[(__bridge NSString*)kCGWindowNumber] integerValue];
		const pid_t owner = [info[(__bridge NSString*)kCGWindowOwnerPID] intValue];
		const char* label = number == panelNumber ? "PANEL" : number == windowNumber ? "WINDOW" : number == hostNumber ? "HOSTMAIN" : owner == me ? "host" : "other";
		out << (shown ? "," : "") << label << "(" << layer << ")";
		if (++shown == 8) {
			break;
		}
	}
	CFRelease(list);
	return out.str();
}

- (void)logOrder:(bool)force
{
	const std::string line = [self orderLine];
	if (force || line != _lastOrder) {
		_lastOrder = line;
		[self log:line];
	}
}

- (void)tick:(NSTimer*)timer
{
	(void)timer;
	[self logOrder:false];
}

- (void)logOrderNow:(id)sender
{
	(void)sender;
	[self logOrder:true];
}

- (void)writeParameter:(id)sender
{
	std::string result;
	{
		std::lock_guard lock(_mutex);
		if (_detached || !_hooks.writeParameter) {
			return;
		}
		result = _hooks.writeParameter();
	}
	[self log:std::string(sender == nil ? "" : "button ") + "write main=" + (pthread_main_np() ? "1" : "0") + " " + result];
}

- (void)windowWillClose:(NSNotification*)notification
{
	if (_closing) {
		return;
	}
	[self log:std::string(notification.object == _panel ? "panel" : "window") + " closed by its close box"];
}

- (void)detach
{
	std::lock_guard lock(_mutex);
	_detached = true;
	_hooks = {};
}

- (void)closeAll
{
	_closing = true;
	[_timer invalidate];
	_timer = nil;
	[_panel close];
	[_window close];
	_panel.delegate = nil;
	_window.delegate = nil;
	_panel = nil;
	_window = nil;
}

@end

namespace hostdump {

struct WindowProbe {
	OGWindowProbeController* controller;
};

bool isMainThread()
{
	return pthread_main_np() != 0;
}

WindowProbe* windowProbeCreate(WindowProbeHooks hooks)
{
	return new WindowProbe{[[OGWindowProbeController alloc] initWithHooks:std::move(hooks)]};
}

void windowProbeOpen(WindowProbe* probe)
{
	OGWindowProbeController* controller = probe->controller;
	if (isMainThread()) {
		[controller open];
	} else {
		dispatch_async(dispatch_get_main_queue(), ^{
			[controller open];
		});
	}
}

void windowProbeDestroy(WindowProbe* probe)
{
	OGWindowProbeController* controller = probe->controller;
	delete probe;
	if (isMainThread()) {
		[controller closeAll];
		[controller detach];
	} else {
		[controller detach];
		dispatch_async(dispatch_get_main_queue(), ^{
			[controller closeAll];
		});
	}
}

}  // namespace hostdump
