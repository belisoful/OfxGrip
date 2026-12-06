// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/TextImage.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

OFXGRIP_NAMESPACE_BEGIN

namespace {

#if defined(__APPLE__) || defined(_WIN32)

std::vector<std::string_view> linesOf(std::string_view text)
{
	std::vector<std::string_view> lines;
	std::size_t start = 0;
	for (;;) {
		const std::size_t end = text.find('\n', start);
		lines.push_back(text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
		if (end == std::string_view::npos) {
			return lines;
		}
		start = end + 1;
	}
}

/*! A blank premultiplied RGBA8 image of the given size. */
ImageBuffer blankTextImage(int width, int height)
{
	ImageDesc desc;
	desc.bounds = {0, 0, width, height};
	desc.regionOfDefinition = desc.bounds;
	desc.depth = BitDepth::UInt8;
	desc.components = Components::RGBA;
	desc.premultiplication = Premultiplication::Premultiplied;
	return ImageBuffer(desc);
}

#endif

#if defined(__APPLE__)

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

CTFontRef fontFor(const TextStyle& style)
{
	CfHeld<CFStringRef> family(CFStringCreateWithBytes(kCFAllocatorDefault, reinterpret_cast<const UInt8*>(style.family.data()), static_cast<CFIndex>(style.family.size()), kCFStringEncodingUTF8, false));
	CfHeld<CTFontRef> base(CTFontCreateWithName(family ? family.get() : CFSTR("Helvetica"), style.size, nullptr));
	if (!base) {
		return nullptr;
	}
	CTFontSymbolicTraits traits = 0;
	if (style.bold) {
		traits |= kCTFontBoldTrait;
	}
	if (style.italic) {
		traits |= kCTFontItalicTrait;
	}
	if (traits != 0) {
		if (CTFontRef styled = CTFontCreateCopyWithSymbolicTraits(base.get(), style.size, nullptr, traits, kCTFontBoldTrait | kCTFontItalicTrait)) {
			return styled;
		}
	}
	return static_cast<CTFontRef>(CFRetain(base.get()));
}

CTLineRef lineFor(std::string_view text, CTFontRef font, CGColorRef color)
{
	CfHeld<CFStringRef> string(CFStringCreateWithBytes(kCFAllocatorDefault, reinterpret_cast<const UInt8*>(text.data()), static_cast<CFIndex>(text.size()), kCFStringEncodingUTF8, false));
	if (!string) {
		return nullptr;
	}
	const void* keys[] = {kCTFontAttributeName, kCTForegroundColorAttributeName};
	const void* values[] = {font, color};
	CfHeld<CFDictionaryRef> attributes(CFDictionaryCreate(kCFAllocatorDefault, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
	CfHeld<CFAttributedStringRef> attributed(CFAttributedStringCreate(kCFAllocatorDefault, string.get(), attributes.get()));
	return attributed ? CTLineCreateWithAttributedString(attributed.get()) : nullptr;
}

std::optional<ImageBuffer> drawText(const std::vector<std::string_view>& lines, const TextStyle& style, int padding)
{
	CfHeld<CTFontRef> font(fontFor(style));
	CfHeld<CGColorSpaceRef> space(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
	if (!font || !space) {
		return std::nullopt;
	}
	const CGFloat components[4] = {std::clamp(style.color.r, 0.0, 1.0), std::clamp(style.color.g, 0.0, 1.0), std::clamp(style.color.b, 0.0, 1.0), std::clamp(style.color.a, 0.0, 1.0)};
	CfHeld<CGColorRef> color(CGColorCreate(space.get(), components));
	std::vector<CTLineRef> made;
	struct Released {
		std::vector<CTLineRef>& lines;
		~Released()
		{
			for (CTLineRef line : lines) {
				if (line != nullptr) {
					CFRelease(line);
				}
			}
		}
	} release{made};
	const CGFloat ascent = CTFontGetAscent(font.get());
	const CGFloat descent = CTFontGetDescent(font.get());
	const CGFloat leading = CTFontGetLeading(font.get());
	const CGFloat lineHeight = std::ceil(ascent + descent + leading);
	double width = 0;
	for (std::string_view text : lines) {
		made.push_back(text.empty() ? nullptr : lineFor(text, font.get(), color.get()));
		if (made.back() != nullptr) {
			width = std::max(width, CTLineGetTypographicBounds(made.back(), nullptr, nullptr, nullptr));
		}
	}
	const int pad = std::max(0, padding);
	const int pixelWidth = static_cast<int>(std::ceil(width)) + 2 * pad;
	const int pixelHeight = static_cast<int>(lineHeight) * static_cast<int>(lines.size()) + 2 * pad;
	if (width <= 0 || pixelHeight <= 2 * pad) {
		return std::nullopt;
	}
	ImageBuffer image = blankTextImage(pixelWidth, pixelHeight);
	const std::size_t rowBytes = static_cast<std::size_t>(pixelWidth) * 4;
	std::vector<std::uint8_t> bitmap(rowBytes * static_cast<std::size_t>(pixelHeight), 0);
	CfHeld<CGContextRef> context(CGBitmapContextCreate(bitmap.data(), static_cast<std::size_t>(pixelWidth), static_cast<std::size_t>(pixelHeight), 8, rowBytes, space.get(), static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big));
	if (!context) {
		return std::nullopt;
	}
	// CoreGraphics puts y = 0 at the bottom; the first line's baseline sits one ascent below the top.
	for (std::size_t i = 0; i < made.size(); ++i) {
		if (made[i] == nullptr) {
			continue;
		}
		const CGFloat baseline = static_cast<CGFloat>(pixelHeight - pad) - static_cast<CGFloat>(i) * lineHeight - ascent;
		CGContextSetTextPosition(context.get(), pad, baseline);
		CTLineDraw(made[i], context.get());
	}
	CGContextFlush(context.get());
	// The bitmap's first row in memory is the top; an OpenFX image's row 0 is the bottom.
	for (int y = 0; y < pixelHeight; ++y) {
		std::memcpy(image.view().pixel(0, y), bitmap.data() + static_cast<std::size_t>(pixelHeight - 1 - y) * rowBytes, rowBytes);
	}
	return image;
}

#elif defined(_WIN32)

std::wstring wide(std::string_view utf8)
{
	if (utf8.empty()) {
		return {};
	}
	const int count = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
	std::wstring out(static_cast<std::size_t>(std::max(0, count)), L'\0');
	if (count > 0) {
		MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), count);
	}
	return out;
}

/*! GDI draws white glyphs on black with grayscale antialiasing. The green channel is the
    coverage, and the style's color is applied from it, so GDI's lack of alpha does not matter. */
std::optional<ImageBuffer> drawText(const std::vector<std::string_view>& lines, const TextStyle& style, int padding)
{
	HDC dc = CreateCompatibleDC(nullptr);
	if (dc == nullptr) {
		return std::nullopt;
	}
	const std::wstring family = wide(style.family);
	HFONT font = CreateFontW(-static_cast<int>(std::lround(style.size)), 0, 0, 0, style.bold ? FW_BOLD : FW_NORMAL, style.italic ? TRUE : FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, family.c_str());
	struct Gdi {
		HDC dc;
		HFONT font;
		HBITMAP bitmap{nullptr};
		~Gdi()
		{
			if (bitmap != nullptr) {
				DeleteObject(bitmap);
			}
			if (font != nullptr) {
				DeleteObject(font);
			}
			DeleteDC(dc);
		}
	} gdi{dc, font};
	if (font == nullptr) {
		return std::nullopt;
	}
	SelectObject(dc, font);
	TEXTMETRICW metrics{};
	GetTextMetricsW(dc, &metrics);
	const int lineHeight = static_cast<int>(metrics.tmHeight + metrics.tmExternalLeading);
	std::vector<std::wstring> texts;
	int width = 0;
	for (std::string_view line : lines) {
		texts.push_back(wide(line));
		SIZE extent{};
		if (!texts.back().empty() && GetTextExtentPoint32W(dc, texts.back().c_str(), static_cast<int>(texts.back().size()), &extent)) {
			width = std::max(width, static_cast<int>(extent.cx));
		}
	}
	const int pad = std::max(0, padding);
	const int pixelWidth = width + 2 * pad;
	const int pixelHeight = lineHeight * static_cast<int>(lines.size()) + 2 * pad;
	if (width <= 0 || lineHeight <= 0) {
		return std::nullopt;
	}
	BITMAPINFO info{};
	info.bmiHeader.biSize = static_cast<DWORD>(sizeof(BITMAPINFOHEADER));
	info.bmiHeader.biWidth = pixelWidth;
	info.bmiHeader.biHeight = -pixelHeight;  // top-down
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	info.bmiHeader.biCompression = BI_RGB;
	void* bits = nullptr;
	gdi.bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
	if (gdi.bitmap == nullptr || bits == nullptr) {
		return std::nullopt;
	}
	SelectObject(dc, gdi.bitmap);
	const std::size_t rowBytes = static_cast<std::size_t>(pixelWidth) * 4;
	std::memset(bits, 0, rowBytes * static_cast<std::size_t>(pixelHeight));
	SetBkMode(dc, TRANSPARENT);
	SetTextColor(dc, RGB(255, 255, 255));
	for (std::size_t i = 0; i < texts.size(); ++i) {
		if (!texts[i].empty()) {
			TextOutW(dc, pad, pad + static_cast<int>(i) * lineHeight, texts[i].c_str(), static_cast<int>(texts[i].size()));
		}
	}
	GdiFlush();
	const double alpha = std::clamp(style.color.a, 0.0, 1.0);
	const double color[3] = {std::clamp(style.color.r, 0.0, 1.0), std::clamp(style.color.g, 0.0, 1.0), std::clamp(style.color.b, 0.0, 1.0)};
	ImageBuffer image = blankTextImage(pixelWidth, pixelHeight);
	const auto* source = static_cast<const std::uint8_t*>(bits);
	for (int y = 0; y < pixelHeight; ++y) {
		// The DIB's first row is the top; an OpenFX image's row 0 is the bottom.
		const std::uint8_t* row = source + static_cast<std::size_t>(pixelHeight - 1 - y) * rowBytes;
		std::uint8_t* target = image.view().pixel(0, y);
		for (int x = 0; x < pixelWidth; ++x) {
			const double coverage = static_cast<double>(row[static_cast<std::size_t>(x) * 4 + 1]) / 255.0;
			const double a = coverage * alpha;
			for (std::size_t c = 0; c < 3; ++c) {
				target[static_cast<std::size_t>(x) * 4 + c] = static_cast<std::uint8_t>(std::lround(color[c] * a * 255.0));
			}
			target[static_cast<std::size_t>(x) * 4 + 3] = static_cast<std::uint8_t>(std::lround(a * 255.0));
		}
	}
	return image;
}

#endif

}  // namespace

bool textRenderingAvailable() noexcept
{
#if defined(__APPLE__) || defined(_WIN32)
	return true;
#else
	return false;
#endif
}

std::optional<ImageBuffer> textImage(std::string_view utf8, const TextStyle& style, int padding)
{
	if (utf8.empty() || !(style.size > 0)) {
		return std::nullopt;
	}
#if defined(__APPLE__) || defined(_WIN32)
	return drawText(linesOf(utf8), style, padding);
#else
	(void)padding;
	return std::nullopt;
#endif
}

OFXGRIP_NAMESPACE_END
