// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The object tracker's Mac engine over Vision. FxGrip's FxGripObjectTracker, request for request.
// This module defines no Objective-C class, so several plug-ins in one host process never clash.
#include <ofxgrip/core/ObjectTracker.hpp>

#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <Vision/Vision.h>

#include <cfloat>
#include <cmath>

#if !__has_feature(objc_arc)
#error "src/mac is compiled with -fobjc-arc"
#endif

OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! The frame as a CGImage over a copy of its bytes. */
CGImageRef imageOf(const TrackerFrame& frame)
{
	if (frame.pixels == nullptr || frame.width <= 0 || frame.height <= 0) {
		return nullptr;
	}
	const std::size_t length = frame.rowBytes * static_cast<std::size_t>(frame.height);
	CFDataRef data = CFDataCreate(kCFAllocatorDefault, frame.pixels, static_cast<CFIndex>(length));
	if (data == nullptr) {
		return nullptr;
	}
	CGDataProviderRef provider = CGDataProviderCreateWithCFData(data);
	CFRelease(data);
	CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
	const auto info = static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipLast) | kCGBitmapByteOrderDefault;
	CGImageRef image = CGImageCreate(static_cast<std::size_t>(frame.width), static_cast<std::size_t>(frame.height), 8, 32, frame.rowBytes, space, info, provider, nullptr, false, kCGRenderingIntentDefault);
	CGColorSpaceRelease(space);
	CGDataProviderRelease(provider);
	return image;
}

CGRect cgRect(const RectD& r)
{
	return CGRectMake(r.x1, r.y1, r.width(), r.height());
}

RectD rectD(CGRect r)
{
	return {CGRectGetMinX(r), CGRectGetMinY(r), CGRectGetMaxX(r), CGRectGetMaxY(r)};
}

TrackerSample sampleOf(VNRectangleObservation* rectangle)
{
	const double rotation = std::atan2(rectangle.topRight.y - rectangle.topLeft.y, rectangle.topRight.x - rectangle.topLeft.x);
	return {rectD(rectangle.boundingBox), rotation, rectangle.confidence};
}

class VisionTrackerEngine final : public TrackerEngine {
public:
	explicit VisionTrackerEngine(TrackerLevel level)
		: level_(level == TrackerLevel::Fast ? VNRequestTrackingLevelFast : VNRequestTrackingLevelAccurate)
	{
		handler_ = [[VNSequenceRequestHandler alloc] init];
	}

	std::optional<TrackerSample> start(const TrackerFrame& frame, const RectD& region, bool rotation) override
	{
		@autoreleasepool {
			reset();
			CGImageRef image = imageOf(frame);
			if (image == nullptr) {
				return std::nullopt;
			}
			std::optional<TrackerSample> seeded;
			if (rotation) {
				if (VNRectangleObservation* rectangle = rectangleNear(image, region)) {
					rectangle_ = rectangle;
					seeded = sampleOf(rectangle);
				}
			}
			CGImageRelease(image);
			if (seeded) {
				return seeded;
			}
			// Without a rectangle, the region alone is tracked with zero rotation.
			object_ = [VNDetectedObjectObservation observationWithBoundingBox:cgRect(region)];
			return TrackerSample{region, 0.0, 1.0f};
		}
	}

	std::optional<TrackerSample> track(const TrackerFrame& frame) override
	{
		@autoreleasepool {
			if (rectangle_ == nil && object_ == nil) {
				return std::nullopt;
			}
			CGImageRef image = imageOf(frame);
			if (image == nullptr) {
				return std::nullopt;
			}
			std::optional<TrackerSample> sample = rectangle_ != nil ? trackRectangle(image) : trackObject(image);
			CGImageRelease(image);
			return sample;
		}
	}

	void reset() override
	{
		@autoreleasepool {
			// A fresh handler starts a new temporal sequence.
			handler_ = [[VNSequenceRequestHandler alloc] init];
			object_ = nil;
			rectangle_ = nil;
		}
	}

private:
	/*! The detected rectangle whose center is nearest the region's center. */
	static VNRectangleObservation* rectangleNear(CGImageRef image, const RectD& region)
	{
		VNDetectRectanglesRequest* request = [[VNDetectRectanglesRequest alloc] init];
		request.maximumObservations = 16;
		request.minimumConfidence = 0.0f;
		VNImageRequestHandler* handler = [[VNImageRequestHandler alloc] initWithCGImage:image options:@{}];
		if (![handler performRequests:@[request] error:nil]) {
			return nil;
		}
		const double cx = (region.x1 + region.x2) / 2;
		const double cy = (region.y1 + region.y2) / 2;
		VNRectangleObservation* best = nil;
		double bestDistance = DBL_MAX;
		for (VNRectangleObservation* candidate in request.results) {
			const double dx = CGRectGetMidX(candidate.boundingBox) - cx;
			const double dy = CGRectGetMidY(candidate.boundingBox) - cy;
			const double distance = dx * dx + dy * dy;
			if (distance < bestDistance) {
				bestDistance = distance;
				best = candidate;
			}
		}
		return best;
	}

	std::optional<TrackerSample> trackRectangle(CGImageRef image)
	{
		VNTrackRectangleRequest* request = [[VNTrackRectangleRequest alloc] initWithRectangleObservation:rectangle_];
		request.trackingLevel = level_;
		if (![handler_ performRequests:@[request] onCGImage:image error:nil]) {
			return std::nullopt;
		}
		id updated = request.results.firstObject;
		if (![updated isKindOfClass:[VNRectangleObservation class]]) {
			return std::nullopt;
		}
		rectangle_ = updated;
		return sampleOf(rectangle_);
	}

	std::optional<TrackerSample> trackObject(CGImageRef image)
	{
		VNTrackObjectRequest* request = [[VNTrackObjectRequest alloc] initWithDetectedObjectObservation:object_];
		request.trackingLevel = level_;
		if (![handler_ performRequests:@[request] onCGImage:image error:nil]) {
			return std::nullopt;
		}
		id updated = request.results.firstObject;
		if (![updated isKindOfClass:[VNDetectedObjectObservation class]]) {
			return std::nullopt;
		}
		object_ = updated;
		return TrackerSample{rectD(object_.boundingBox), 0.0, object_.confidence};
	}

	VNRequestTrackingLevel level_;
	VNSequenceRequestHandler* handler_{nil};
	VNDetectedObjectObservation* object_{nil};
	VNRectangleObservation* rectangle_{nil};
};

}  // namespace

std::unique_ptr<TrackerEngine> makeVisionTrackerEngine(TrackerLevel level)
{
	@autoreleasepool {
		return std::make_unique<VisionTrackerEngine>(level);
	}
}

OFXGRIP_NAMESPACE_END
