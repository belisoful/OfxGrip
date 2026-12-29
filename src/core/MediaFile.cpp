// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
//
// Small pictures through ImageIO and AVFoundation. The Windows side is `src/win/MediaFile.cpp`.
#include <ofxgrip/core/MediaFile.hpp>

#if defined(__APPLE__)

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>

#include <cstring>
#include <string>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

// Defined by the Mac platform module (src/mac/MovieFile.mm). The movie is null when nothing reads the file,
// and the frame is a retained image or null.
std::shared_ptr<void> openMacMovie(const std::string& path, int longestSide, double& duration);
CGImageRef copyMacMovieFrame(void* movie, double seconds);

namespace {

template <typename T>
class CfHeld {
public:
	explicit CfHeld(T object = nullptr) noexcept : object_(object) {}
	~CfHeld()
	{
		if (object_ != nullptr) {
			CFRelease(object_);
		}
	}
	CfHeld(const CfHeld&) = delete;
	CfHeld& operator=(const CfHeld&) = delete;
	T get() const noexcept { return object_; }
	explicit operator bool() const noexcept { return object_ != nullptr; }

private:
	T object_;
};

std::optional<ImageBuffer> pictureOf(CGImageRef image)
{
	const std::size_t width = CGImageGetWidth(image);
	const std::size_t height = CGImageGetHeight(image);
	const CfHeld<CGColorSpaceRef> space(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
	if (width == 0 || height == 0 || !space) {
		return std::nullopt;
	}
	ImageDesc desc;
	desc.bounds = {0, 0, static_cast<int>(width), static_cast<int>(height)};
	desc.regionOfDefinition = desc.bounds;
	desc.depth = BitDepth::UInt8;
	desc.components = Components::RGBA;
	ImageBuffer picture(desc);
	const std::size_t rowBytes = picture.rowBytes();
	const CfHeld<CGContextRef> context(CGBitmapContextCreate(picture.bytes().data(), width, height, 8, rowBytes, space.get(), static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big));
	if (!context) {
		return std::nullopt;
	}
	// The context stores the top row first, so the image is drawn upside down.
	CGContextTranslateCTM(context.get(), 0, static_cast<CGFloat>(height));
	CGContextScaleCTM(context.get(), 1, -1);
	CGContextDrawImage(context.get(), CGRectMake(0, 0, static_cast<CGFloat>(width), static_cast<CGFloat>(height)), image);
	CGContextFlush(context.get());
	return picture;
}

class MacMovie final : public MovieReader {
public:
	MacMovie(std::shared_ptr<void> movie, double duration) : movie_(std::move(movie)), duration_(duration) {}
	double duration() const noexcept override { return duration_; }
	std::optional<ImageBuffer> pictureAt(double seconds) override
	{
		const CfHeld<CGImageRef> frame(copyMacMovieFrame(movie_.get(), seconds));
		return frame ? pictureOf(frame.get()) : std::nullopt;
	}

private:
	std::shared_ptr<void> movie_;
	double duration_;
};

}  // namespace

std::optional<ImageBuffer> readImageFile(const std::filesystem::path& file, int longestSide)
{
	const std::string& path = file.native();
	const CfHeld<CFURLRef> url(CFURLCreateFromFileSystemRepresentation(kCFAllocatorDefault, reinterpret_cast<const UInt8*>(path.data()), static_cast<CFIndex>(path.size()), false));
	const CfHeld<CGImageSourceRef> source(url && longestSide > 0 ? CGImageSourceCreateWithURL(url.get(), nullptr) : nullptr);
	if (!source) {
		return std::nullopt;
	}
	// The image decodes at the reduced size, so a large file costs little memory.
	const CfHeld<CFNumberRef> side(CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &longestSide));
	const void* keys[] = {kCGImageSourceCreateThumbnailFromImageAlways, kCGImageSourceCreateThumbnailWithTransform, kCGImageSourceThumbnailMaxPixelSize};
	const void* values[] = {kCFBooleanTrue, kCFBooleanTrue, side.get()};
	const CfHeld<CFDictionaryRef> options(CFDictionaryCreate(kCFAllocatorDefault, keys, values, 3, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
	const CfHeld<CGImageRef> image(CGImageSourceCreateThumbnailAtIndex(source.get(), 0, options.get()));
	return image ? pictureOf(image.get()) : std::nullopt;
}

std::unique_ptr<MovieReader> openMovieFile(const std::filesystem::path& file, int longestSide)
{
	double duration = 0;
	std::shared_ptr<void> movie = longestSide > 0 ? openMacMovie(file.native(), longestSide, duration) : nullptr;
	return movie != nullptr ? std::make_unique<MacMovie>(std::move(movie), duration) : nullptr;
}

OFXGRIP_NAMESPACE_END

#elif !defined(_WIN32)

OFXGRIP_NAMESPACE_BEGIN

std::optional<ImageBuffer> readImageFile(const std::filesystem::path&, int)
{
	return std::nullopt;
}

std::unique_ptr<MovieReader> openMovieFile(const std::filesystem::path&, int)
{
	return nullptr;
}

OFXGRIP_NAMESPACE_END

#endif
