// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The frames of a movie file through AVFoundation, for MediaFile.cpp. The framework loads at the first
// movie. A linked one would load into the host with every plug-in, and few plug-ins read a movie.
#include <ofxgrip/core/Types.hpp>

#import <AVFoundation/AVFoundation.h>

#include <cmath>
#include <memory>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

namespace {

Class movieClass(NSString* name)
{
	Class found = NSClassFromString(name);
	if (found == nil) {
		[[NSBundle bundleWithPath:@"/System/Library/Frameworks/AVFoundation.framework"] load];
		found = NSClassFromString(name);
	}
	return found;
}

/*! A time, without the functions of CoreMedia. */
CMTime timeOf(double seconds) noexcept
{
	constexpr CMTimeScale scale = 90000;
	return CMTime{static_cast<CMTimeValue>(std::llround(seconds * scale)), scale, kCMTimeFlags_Valid, 0};
}

}  // namespace

std::shared_ptr<void> openMacMovie(const std::string& path, int longestSide, double& duration)
{
	@autoreleasepool {
		NSURL* url = [NSURL fileURLWithFileSystemRepresentation:path.c_str() isDirectory:NO relativeToURL:nil];
		AVURLAsset* asset = url != nil ? [movieClass(@"AVURLAsset") URLAssetWithURL:url options:nil] : nil;
		if (asset == nil || [asset tracksWithMediaType:@"vide"].count == 0) {
			return nullptr;
		}
		AVAssetImageGenerator* generator = [movieClass(@"AVAssetImageGenerator") assetImageGeneratorWithAsset:asset];
		if (generator == nil) {
			return nullptr;
		}
		generator.appliesPreferredTrackTransform = YES;
		generator.maximumSize = CGSizeMake(longestSide, longestSide);
		generator.requestedTimeToleranceBefore = timeOf(0);
		generator.requestedTimeToleranceAfter = timeOf(0);
		const CMTime length = asset.duration;
		const bool numeric = (length.flags & (kCMTimeFlags_Valid | kCMTimeFlags_ImpliedValueFlagsMask)) == kCMTimeFlags_Valid && length.timescale > 0;
		duration = numeric ? static_cast<double>(length.value) / length.timescale : 0;
		return std::shared_ptr<void>(const_cast<void*>(CFBridgingRetain(generator)), [](void* held) { CFRelease(held); });
	}
}

CGImageRef copyMacMovieFrame(void* movie, double seconds)
{
	@autoreleasepool {
		return [(__bridge AVAssetImageGenerator*)movie copyCGImageAtTime:timeOf(seconds) actualTime:nullptr error:nil];
	}
}

OFXGRIP_NAMESPACE_END
