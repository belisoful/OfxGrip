// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  StoreKitLauncher.mm
	@brief Opens a StoreKit wrapper app with a URL, for the StoreKit licensing provider.

	Introduced in OfxGrip 0.5.0.
*/
#import <AppKit/AppKit.h>

#include <ofxgrip/core/Types.hpp>

#include <string>

OFXGRIP_NAMESPACE_BEGIN

bool openApplicationWithUrl(const std::string& application, const std::string& url, bool activate)
{
	@autoreleasepool {
		NSString* name = [NSString stringWithUTF8String:application.c_str()];
		NSURL* target = [NSURL URLWithString:[NSString stringWithUTF8String:url.c_str()]];
		if (name.length == 0 || target == nil) {
			return false;
		}
		NSWorkspace* workspace = NSWorkspace.sharedWorkspace;
		NSURL* app = [name hasPrefix:@"/"] ? [NSURL fileURLWithPath:name isDirectory:YES] : [workspace URLForApplicationWithBundleIdentifier:name];
		if (app == nil || ![NSFileManager.defaultManager fileExistsAtPath:app.path]) {
			return false;
		}
		NSWorkspaceOpenConfiguration* configuration = [NSWorkspaceOpenConfiguration configuration];
		configuration.activates = activate ? YES : NO;
		configuration.promptsUserIfNeeded = activate ? YES : NO;
		[workspace openURLs:@[target] withApplicationAtURL:app configuration:configuration completionHandler:^(NSRunningApplication*, NSError* error) {
			if (error != nil) {
				NSLog(@"OfxGrip StoreKit: %@ did not open for %@: %@", app.lastPathComponent, target, error);
			}
		}];
		return true;
	}
}

OFXGRIP_NAMESPACE_END
