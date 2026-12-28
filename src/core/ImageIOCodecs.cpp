// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
//
// FxGrip's lossy image codecs over ImageIO. A payload is FxGrip's: a binary property list with
// the color container under "c", the alpha container under "a" when the image has alpha, and
// the containers' component depth under "d". Alpha always travels in its own container, so no
// premultiplication touches the color.
#include "SystemImageCodecs.hpp"

#if defined(__APPLE__)

#include <ofxgrip/core/Image.hpp>

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>

#include <algorithm>
#include <cmath>
#include <cstring>

OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! Releases a CoreFoundation object at scope exit. */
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

CFStringRef typeIdentifierFor(Compression compression) noexcept
{
	switch (compression) {
	case Compression::JPEG: return CFSTR("public.jpeg");
	case Compression::HEIC: return CFSTR("public.heic");
	case Compression::AVIF: return CFSTR("public.avif");
	default: return nullptr;
	}
}

/*! JPEG carries 8 bits. HEIC and AVIF carry 8 bits for an 8-bit source and 16 otherwise. */
int containerDepthFor(Compression compression, BitDepth source) noexcept
{
	if (compression == Compression::JPEG || source == BitDepth::UInt8) {
		return 8;
	}
	return 16;
}

void writePlaneComponent(std::uint8_t* at, int depth, float value) noexcept
{
	const float unit = clampedToUnit(value);
	if (depth == 8) {
		*at = static_cast<std::uint8_t>(std::lround(unit * 255.0f));
		return;
	}
	const auto wide = static_cast<std::uint16_t>(std::lround(unit * 65535.0f));
	std::memcpy(at, &wide, sizeof wide);
}

float readPlaneComponent(const std::uint8_t* at, int depth) noexcept
{
	if (depth == 8) {
		return static_cast<float>(*at) / 255.0f;
	}
	std::uint16_t wide = 0;
	std::memcpy(&wide, at, sizeof wide);
	return static_cast<float>(wide) / 65535.0f;
}

/*! One container from a tightly packed plane of 1 or 3 channels. */
CFDataRef encodedPlane(const Bytes& plane, int width, int height, int channels, int depth, CFStringRef type, float quality)
{
	CfHeld<CGColorSpaceRef> space(CGColorSpaceCreateWithName(channels == 1 ? kCGColorSpaceGenericGrayGamma2_2 : kCGColorSpaceSRGB));
	CfHeld<CFDataRef> bytes(CFDataCreate(kCFAllocatorDefault, plane.data(), static_cast<CFIndex>(plane.size())));
	if (!space || !bytes) {
		return nullptr;
	}
	CfHeld<CGDataProviderRef> provider(CGDataProviderCreateWithCFData(bytes.get()));
	CGBitmapInfo info = static_cast<CGBitmapInfo>(kCGImageAlphaNone);
	if (depth == 16) {
		info |= kCGBitmapByteOrder16Host;
	}
	const auto w = static_cast<std::size_t>(width);
	const auto d = static_cast<std::size_t>(depth);
	const auto c = static_cast<std::size_t>(channels);
	CfHeld<CGImageRef> image(CGImageCreate(w, static_cast<std::size_t>(height), d, d * c, w * c * d / 8, space.get(), info, provider.get(), nullptr, false, kCGRenderingIntentDefault));
	if (!image) {
		return nullptr;
	}
	CFMutableDataRef encoded = CFDataCreateMutable(kCFAllocatorDefault, 0);
	CfHeld<CGImageDestinationRef> destination(CGImageDestinationCreateWithData(encoded, type, 1, nullptr));
	if (!destination) {
		CFRelease(encoded);
		return nullptr;
	}
	const double clamped = std::clamp(static_cast<double>(quality), 0.0, 1.0);
	CfHeld<CFNumberRef> q(CFNumberCreate(kCFAllocatorDefault, kCFNumberDoubleType, &clamped));
	const void* keys[] = {kCGImageDestinationLossyCompressionQuality};
	const void* values[] = {q.get()};
	CfHeld<CFDictionaryRef> properties(CFDictionaryCreate(kCFAllocatorDefault, keys, values, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
	CGImageDestinationAddImage(destination.get(), image.get(), properties.get());
	if (!CGImageDestinationFinalize(destination.get()) || CFDataGetLength(encoded) == 0) {
		CFRelease(encoded);
		return nullptr;
	}
	return encoded;
}

/*! Retries a refused gray plane as replicated RGB: some encoders (AVIF at 16 bits) take no
    gray input, and the decode reads either shape the same way. */
CFDataRef encodedPlaneAdaptive(const Bytes& plane, int width, int height, int channels, int depth, CFStringRef type, float quality)
{
	if (CFDataRef encoded = encodedPlane(plane, width, height, channels, depth, type, quality)) {
		return encoded;
	}
	if (channels != 1) {
		return nullptr;
	}
	const std::size_t unit = static_cast<std::size_t>(depth / 8);
	const std::size_t count = plane.size() / unit;
	Bytes replicated(count * 3 * unit);
	for (std::size_t i = 0; i < count; ++i) {
		for (std::size_t k = 0; k < 3; ++k) {
			std::memcpy(replicated.data() + (i * 3 + k) * unit, plane.data() + i * unit, unit);
		}
	}
	return encodedPlane(replicated, width, height, 3, depth, type, quality);
}

/*! A container drawn into RGBA at `depth`. The container has no alpha, so the premultiplied
    context leaves the color as it is. */
bool decodedPlaneRGBA(CFDataRef container, int width, int height, int depth, Bytes& out)
{
	CfHeld<CGImageSourceRef> source(CGImageSourceCreateWithData(container, nullptr));
	if (!source) {
		return false;
	}
	CfHeld<CGImageRef> image(CGImageSourceCreateImageAtIndex(source.get(), 0, nullptr));
	if (!image || static_cast<int>(CGImageGetWidth(image.get())) != width || static_cast<int>(CGImageGetHeight(image.get())) != height) {
		return false;
	}
	const auto w = static_cast<std::size_t>(width);
	const auto d = static_cast<std::size_t>(depth);
	out.assign(w * static_cast<std::size_t>(height) * 4 * d / 8, 0);
	CfHeld<CGColorSpaceRef> space(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
	CGBitmapInfo info = static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast);
	if (depth == 16) {
		info |= kCGBitmapByteOrder16Host;
	}
	CfHeld<CGContextRef> context(CGBitmapContextCreate(out.data(), w, static_cast<std::size_t>(height), d, w * 4 * d / 8, space.get(), info));
	if (!context) {
		return false;
	}
	CGContextDrawImage(context.get(), CGRectMake(0, 0, width, height), image.get());
	return true;
}

class ImageIOCodec final : public ImageCodec {
public:
	explicit ImageIOCodec(Compression compression) noexcept : compression_(compression) {}
	Compression compression() const noexcept override { return compression_; }

	std::optional<Bytes> encode(const ImageGeometry& geometry, std::span<const std::uint8_t> pixels, float quality) const override
	{
		if (!geometry.valid() || pixels.size() != geometry.byteCount()) {
			return std::nullopt;
		}
		if (geometry.components == Components::XY) {
			return std::nullopt;  // A container holds one, three, or four channels.
		}
		const int depth = containerDepthFor(compression_, geometry.depth);
		const std::size_t unit = static_cast<std::size_t>(depth / 8);
		const std::size_t sourceChannels = componentCount(geometry.components);
		// An alpha-only image travels as one gray container, the color slot.
		const std::size_t colorChannels = sourceChannels >= 3 ? 3 : 1;
		const bool splitAlpha = geometry.components == Components::RGBA;
		const std::size_t count = static_cast<std::size_t>(geometry.width) * static_cast<std::size_t>(geometry.height);
		Bytes color(count * colorChannels * unit);
		Bytes alpha(splitAlpha ? count * unit : 0);
		const std::size_t pixelBytes = geometry.pixelBytes();
		for (std::size_t i = 0; i < count; ++i) {
			const std::uint8_t* pixel = pixels.data() + i * pixelBytes;
			for (std::size_t c = 0; c < colorChannels; ++c) {
				writePlaneComponent(color.data() + (i * colorChannels + c) * unit, depth, readComponent(pixel, geometry.depth, c));
			}
			if (splitAlpha) {
				writePlaneComponent(alpha.data() + i * unit, depth, readComponent(pixel, geometry.depth, 3));
			}
		}
		CFStringRef type = typeIdentifierFor(compression_);
		CfHeld<CFDataRef> colorContainer(encodedPlaneAdaptive(color, geometry.width, geometry.height, static_cast<int>(colorChannels), depth, type, quality));
		if (!colorContainer) {
			return std::nullopt;
		}
		CfHeld<CFDataRef> alphaContainer(splitAlpha ? encodedPlaneAdaptive(alpha, geometry.width, geometry.height, 1, depth, type, quality) : nullptr);
		if (splitAlpha && !alphaContainer) {
			return std::nullopt;
		}
		CfHeld<CFNumberRef> depthNumber(CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &depth));
		CfHeld<CFMutableDictionaryRef> envelope(CFDictionaryCreateMutable(kCFAllocatorDefault, 3, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
		CFDictionarySetValue(envelope.get(), CFSTR("d"), depthNumber.get());
		CFDictionarySetValue(envelope.get(), CFSTR("c"), colorContainer.get());
		if (splitAlpha) {
			CFDictionarySetValue(envelope.get(), CFSTR("a"), alphaContainer.get());
		}
		CfHeld<CFDataRef> serialized(CFPropertyListCreateData(kCFAllocatorDefault, envelope.get(), kCFPropertyListBinaryFormat_v1_0, 0, nullptr));
		if (!serialized) {
			return std::nullopt;
		}
		const std::uint8_t* begin = CFDataGetBytePtr(serialized.get());
		return Bytes(begin, begin + CFDataGetLength(serialized.get()));
	}

	std::optional<Bytes> decode(const ImageGeometry& geometry, std::span<const std::uint8_t> payload) const override
	{
		if (!geometry.valid() || payload.empty()) {
			return std::nullopt;
		}
		CfHeld<CFDataRef> data(CFDataCreate(kCFAllocatorDefault, payload.data(), static_cast<CFIndex>(payload.size())));
		CfHeld<CFPropertyListRef> list(data ? CFPropertyListCreateWithData(kCFAllocatorDefault, data.get(), kCFPropertyListImmutable, nullptr, nullptr) : nullptr);
		if (!list || CFGetTypeID(list.get()) != CFDictionaryGetTypeID()) {
			return std::nullopt;
		}
		auto envelope = static_cast<CFDictionaryRef>(list.get());
		const auto* depthValue = static_cast<CFNumberRef>(CFDictionaryGetValue(envelope, CFSTR("d")));
		const auto* colorValue = static_cast<CFDataRef>(CFDictionaryGetValue(envelope, CFSTR("c")));
		const auto* alphaValue = static_cast<CFDataRef>(CFDictionaryGetValue(envelope, CFSTR("a")));
		int depth = 0;
		if (depthValue == nullptr || CFGetTypeID(depthValue) != CFNumberGetTypeID() || !CFNumberGetValue(depthValue, kCFNumberIntType, &depth) || (depth != 8 && depth != 16)) {
			return std::nullopt;
		}
		if (colorValue == nullptr || CFGetTypeID(colorValue) != CFDataGetTypeID()) {
			return std::nullopt;
		}
		const bool hasAlpha = alphaValue != nullptr && CFGetTypeID(alphaValue) == CFDataGetTypeID();
		Bytes colorRGBA;
		Bytes alphaRGBA;
		if (!decodedPlaneRGBA(colorValue, geometry.width, geometry.height, depth, colorRGBA)) {
			return std::nullopt;
		}
		if (hasAlpha && !decodedPlaneRGBA(alphaValue, geometry.width, geometry.height, depth, alphaRGBA)) {
			return std::nullopt;
		}
		const std::size_t unit = static_cast<std::size_t>(depth / 8);
		const std::size_t count = static_cast<std::size_t>(geometry.width) * static_cast<std::size_t>(geometry.height);
		const std::size_t channels = componentCount(geometry.components);
		const std::size_t pixelBytes = geometry.pixelBytes();
		Bytes pixels(geometry.byteCount());
		for (std::size_t i = 0; i < count; ++i) {
			const std::uint8_t* rgba = colorRGBA.data() + i * 4 * unit;
			std::uint8_t* target = pixels.data() + i * pixelBytes;
			for (std::size_t c = 0; c < channels; ++c) {
				float value = 1.0f;
				if (geometry.components == Components::Alpha || c < 3) {
					value = readPlaneComponent(rgba + c * unit, depth);
				} else if (hasAlpha) {
					value = readPlaneComponent(alphaRGBA.data() + i * 4 * unit, depth);
				}
				writeComponent(target, geometry.depth, c, value);
			}
		}
		return pixels;
	}

private:
	Compression compression_;
};

}  // namespace

void addImageIOCodecs(CodecMap& codecs)
{
	CfHeld<CFArrayRef> types(CGImageDestinationCopyTypeIdentifiers());
	if (!types) {
		return;
	}
	const CFRange all = CFRangeMake(0, CFArrayGetCount(types.get()));
	for (Compression compression : {Compression::JPEG, Compression::HEIC, Compression::AVIF}) {
		if (CFArrayContainsValue(types.get(), all, typeIdentifierFor(compression))) {
			codecs[compression] = std::make_shared<ImageIOCodec>(compression);
		}
	}
}

OFXGRIP_NAMESPACE_END

#endif
