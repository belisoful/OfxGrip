// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Mac color dialog: the system's color panel, run as a dialog. This module defines no Objective-C
// class, so its buttons stop the dialog through the application object.
#include <ofxgrip/core/ColorPicker.hpp>

#import <AppKit/AppKit.h>

#if !__has_feature(objc_arc)
#error "src/mac is compiled with -fobjc-arc"
#endif

OFXGRIP_NAMESPACE_BEGIN

namespace {

NSView* makeButtons()
{
	NSButton* accept = [NSButton buttonWithTitle:@"OK" target:NSApp action:@selector(stopModal)];
	accept.keyEquivalent = @"\r";
	NSButton* cancel = [NSButton buttonWithTitle:@"Cancel" target:NSApp action:@selector(abortModal)];
	cancel.keyEquivalent = @"\033";
	NSStackView* row = [NSStackView stackViewWithViews:@[ cancel, accept ]];
	row.distribution = NSStackViewDistributionFillEqually;
	row.edgeInsets = NSEdgeInsetsMake(8, 12, 12, 12);
	const NSSize size = row.fittingSize;
	row.frame = NSMakeRect(0, 0, size.width, size.height);
	return row;
}

}  // namespace

Result<std::optional<RGB>> pickColorInPanel(const std::string& title, const RGB& start)
{
	if (NSApp == nil) {
		return Error::make(ErrorCode::Unsupported, "This process has no user interface.");
	}
	@autoreleasepool {
		// The host shares this panel, so what the dialog changes goes back. The panel tells nobody whom it
		// informs, and a host that shows it states its target again.
		NSColorPanel* panel = NSColorPanel.sharedColorPanel;
		NSString* const formerTitle = panel.title;
		NSView* const formerAccessory = panel.accessoryView;
		NSColor* const formerColor = panel.color;
		const id<NSWindowDelegate> formerDelegate = panel.delegate;
		const BOOL formerAlpha = panel.showsAlpha;
		const BOOL wasVisible = panel.visible;
		[panel setTarget:nil];
		[panel setAction:nil];
		panel.delegate = nil;
		NSString* const shown = [NSString stringWithUTF8String:title.c_str()];
		if (shown.length > 0) {
			panel.title = shown;
		}
		panel.showsAlpha = NO;
		panel.accessoryView = makeButtons();
		panel.color = [NSColor colorWithSRGBRed:start.r green:start.g blue:start.b alpha:1];

		// The panel's close button cancels.
		const id closing = [NSNotificationCenter.defaultCenter addObserverForName:NSWindowWillCloseNotification
		                                                                   object:panel
		                                                                    queue:nil
		                                                               usingBlock:^(NSNotification*) { [NSApp stopModalWithCode:NSModalResponseAbort]; }];
		const NSModalResponse answer = [NSApp runModalForWindow:panel];
		[NSNotificationCenter.defaultCenter removeObserver:closing];
		NSColor* const picked = [panel.color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];

		panel.accessoryView = formerAccessory;
		panel.showsAlpha = formerAlpha;
		panel.color = formerColor;
		panel.title = formerTitle;
		panel.delegate = formerDelegate;
		if (!wasVisible) {
			[panel orderOut:nil];
		}
		if (answer != NSModalResponseStop || picked == nil) {
			return std::optional<RGB>();
		}
		return std::optional<RGB>(RGB{picked.redComponent, picked.greenComponent, picked.blueComponent});
	}
}

OFXGRIP_NAMESPACE_END
