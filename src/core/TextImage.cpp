// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/TextImage.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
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
#else
#include "FreeType.hpp"
#endif

OFXGRIP_NAMESPACE_BEGIN

namespace {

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

#if !defined(__APPLE__)

/*! The style's color over a coverage of 8 bits per pixel. `stride` leads to the coverage of the next
    pixel, and `rowBytes` to the row below. */
ImageBuffer coloredText(const std::uint8_t* coverage, std::size_t stride, std::size_t rowBytes, int width, int height, const RGBA& color)
{
	const double alpha = std::clamp(color.a, 0.0, 1.0);
	const double rgb[3] = {std::clamp(color.r, 0.0, 1.0), std::clamp(color.g, 0.0, 1.0), std::clamp(color.b, 0.0, 1.0)};
	ImageBuffer image = blankTextImage(width, height);
	for (int y = 0; y < height; ++y) {
		// The coverage starts with the top row; an OpenFX image's row 0 is the bottom.
		const std::uint8_t* row = coverage + static_cast<std::size_t>(height - 1 - y) * rowBytes;
		std::uint8_t* target = image.view().pixel(0, y);
		for (int x = 0; x < width; ++x, row += stride, target += 4) {
			const double a = static_cast<double>(*row) / 255.0 * alpha;
			for (std::size_t c = 0; c < 3; ++c) {
				target[c] = static_cast<std::uint8_t>(std::lround(rgb[c] * a * 255.0));
			}
			target[3] = static_cast<std::uint8_t>(std::lround(a * 255.0));
		}
	}
	return image;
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
	return coloredText(static_cast<const std::uint8_t*>(bits) + 1, 4, rowBytes, pixelWidth, pixelHeight, style.color);
}

#else

/*! The next character of a UTF-8 text, which moves past it. A broken sequence reads as U+FFFD. */
unsigned long nextCharacter(std::string_view& text)
{
	constexpr unsigned long kReplacement = 0xFFFD;
	const auto byte = [&text](std::size_t i) { return static_cast<unsigned long>(static_cast<unsigned char>(text[i])); };
	const unsigned long lead = byte(0);
	const std::size_t length = lead < 0x80 ? 1 : lead >= 0xF0 && lead < 0xF5 ? 4 : lead >= 0xE0 && lead < 0xF0 ? 3 : lead >= 0xC2 && lead < 0xE0 ? 2 : 0;
	if (length == 1) {
		text.remove_prefix(1);
		return lead;
	}
	unsigned long character = lead & (0xFFu >> (length + 1));
	std::size_t read = 1;
	while (read < length && read < text.size() && (byte(read) & 0xC0) == 0x80) {
		character = character << 6 | (byte(read) & 0x3F);
		++read;
	}
	text.remove_prefix(read);
	const bool overlong = (length == 3 && character < 0x800) || (length == 4 && character < 0x10000);
	const bool surrogate = character >= 0xD800 && character < 0xE000;
	return length == 0 || read < length || overlong || surrogate || character > 0x10FFFF ? kReplacement : character;
}

/*! The fonts fontconfig offers for a style, the best first, opened as a character needs them. FreeType
    allows one library per thread, so every rendering has its own. */
class Typefaces {
public:
	Typefaces(const FreeType& ft, const Fontconfig& fc, const TextStyle& style) : ft_(ft), fc_(fc), style_(style)
	{
		if (ft_.initialize(&library_) != 0) {
			library_ = nullptr;
			return;
		}
		FcPattern* pattern = fc_.patternCreate();
		if (pattern == nullptr) {
			return;
		}
		fc_.patternAddString(pattern, "family", reinterpret_cast<const unsigned char*>(style.family.c_str()));
		fc_.patternAddInteger(pattern, "weight", style.bold ? Fontconfig::kWeightBold : Fontconfig::kWeightRegular);
		fc_.patternAddInteger(pattern, "slant", style.italic ? Fontconfig::kSlantItalic : Fontconfig::kSlantRoman);
		fc_.configSubstitute(nullptr, pattern, Fontconfig::kMatchPattern);
		fc_.defaultSubstitute(pattern);
		int result = 0;
		fonts_ = fc_.fontSort(nullptr, pattern, 1, nullptr, &result);
		fc_.patternDestroy(pattern);
	}
	Typefaces(const Typefaces&) = delete;
	Typefaces& operator=(const Typefaces&) = delete;
	~Typefaces()
	{
		for (FtFace* face : faces_) {
			if (face != nullptr) {
				ft_.doneFace(face);
			}
		}
		if (fonts_ != nullptr) {
			fc_.fontSetDestroy(fonts_);
		}
		if (library_ != nullptr) {
			ft_.finish(library_);
		}
	}

	/*! The first font that opens. Its metrics space the lines. */
	FtFace* primary()
	{
		for (std::size_t i = 0; i < count(); ++i) {
			if (FtFace* face = at(i)) {
				return face;
			}
		}
		return nullptr;
	}
	/*! The first font with a glyph for the character, or the primary one and its missing glyph. */
	std::pair<FtFace*, unsigned> glyphFor(unsigned long character)
	{
		for (std::size_t i = 0; i < count(); ++i) {
			if (FtFace* face = at(i)) {
				if (const unsigned glyph = ft_.charIndex(face, character); glyph != 0) {
					return {face, glyph};
				}
			}
		}
		return {primary(), 0};
	}

private:
	std::size_t count() const noexcept { return fonts_ != nullptr && library_ != nullptr && fonts_->nfont > 0 ? static_cast<std::size_t>(fonts_->nfont) : 0; }
	FtFace* at(std::size_t i)
	{
		if (i < faces_.size()) {
			return faces_[i];
		}
		unsigned char* file = nullptr;
		int index = 0;
		fc_.patternGetInteger(fonts_->fonts[i], "index", 0, &index);
		FtFace* face = nullptr;
		if (fc_.patternGetString(fonts_->fonts[i], "file", 0, &file) == Fontconfig::kResultMatch && file != nullptr && ft_.newFace(library_, reinterpret_cast<const char*>(file), index, &face) == 0
		    && ft_.setCharSize(face, 0, std::lround(style_.size * 64), 72, 72) != 0) {
			// A bitmap font has only its own sizes.
			ft_.doneFace(face);
			face = nullptr;
		}
		faces_.push_back(face);
		return face;
	}

	const FreeType& ft_;
	const Fontconfig& fc_;
	const TextStyle& style_;
	FtLibrary library_{nullptr};
	FcFontSet* fonts_{nullptr};
	std::vector<FtFace*> faces_;
};

/*! A glyph and where its origin lies on its line, in 64ths of a pixel. */
struct PlacedGlyph {
	FtFace* face;
	unsigned glyph;
	long x;
};

/*! Loads a glyph's outline, with a drawn bold or italic when the font has none of its own. */
bool loadGlyph(const FreeType& ft, const PlacedGlyph& glyph, const TextStyle& style, FtVector offset)
{
	ft.setTransform(glyph.face, nullptr, &offset);
	if (ft.loadGlyph(glyph.face, glyph.glyph, FreeType::kLoadNoHinting | FreeType::kLoadNoBitmap) != 0) {
		return false;
	}
	if (style.bold && (glyph.face->styleFlags & FreeType::kStyleBold) == 0) {
		ft.embolden(glyph.face->glyph);
	}
	if (style.italic && (glyph.face->styleFlags & FreeType::kStyleItalic) == 0) {
		ft.oblique(glyph.face->glyph);
	}
	return true;
}

std::optional<ImageBuffer> drawText(const std::vector<std::string_view>& lines, const TextStyle& style, int padding)
{
	const FreeType* ft = FreeType::shared();
	const Fontconfig* fc = Fontconfig::shared();
	if (ft == nullptr || fc == nullptr) {
		return std::nullopt;
	}
	Typefaces faces(*ft, *fc, style);
	FtFace* primary = faces.primary();
	if (primary == nullptr) {
		return std::nullopt;
	}
	const long ascent = primary->size->ascender;
	const int lineHeight = static_cast<int>(std::ceil(static_cast<double>(std::max(primary->size->height, ascent - primary->size->descender)) / 64));
	std::vector<std::vector<PlacedGlyph>> placed;
	long width = 0;
	for (std::string_view line : lines) {
		std::vector<PlacedGlyph>& glyphs = placed.emplace_back();
		long pen = 0;
		while (!line.empty()) {
			const auto [face, glyph] = faces.glyphFor(nextCharacter(line));
			if (!glyphs.empty() && glyphs.back().face == face) {
				FtVector kerning{0, 0};
				if (ft->kerning(face, glyphs.back().glyph, glyph, 1, &kerning) == 0) {
					pen += kerning.x;
				}
			}
			glyphs.push_back({face, glyph, pen});
			if (loadGlyph(*ft, glyphs.back(), style, {0, 0})) {
				pen += face->glyph->advance.x;
			}
		}
		width = std::max(width, pen);
	}
	const int pad = std::max(0, padding);
	const int pixelWidth = static_cast<int>(std::ceil(static_cast<double>(width) / 64)) + 2 * pad;
	const int pixelHeight = lineHeight * static_cast<int>(lines.size()) + 2 * pad;
	if (width <= 0 || lineHeight <= 0) {
		return std::nullopt;
	}
	const std::size_t rowBytes = static_cast<std::size_t>(pixelWidth);
	std::vector<std::uint8_t> coverage(rowBytes * static_cast<std::size_t>(pixelHeight), 0);
	for (std::size_t i = 0; i < placed.size(); ++i) {
		const int baseline = pad + static_cast<int>(i) * lineHeight + static_cast<int>(std::lround(static_cast<double>(ascent) / 64));
		for (const PlacedGlyph& glyph : placed[i]) {
			// The part of the position below a pixel moves the outline.
			if (!loadGlyph(*ft, glyph, style, {glyph.x % 64, 0}) || ft->renderGlyph(glyph.face->glyph, 0) != 0) {
				continue;
			}
			const FtBitmap& bitmap = glyph.face->glyph->bitmap;
			if (bitmap.pixelMode != FreeType::kPixelModeGray || bitmap.buffer == nullptr) {
				continue;
			}
			const int left = pad + static_cast<int>(glyph.x / 64) + glyph.face->glyph->bitmapLeft;
			const int top = baseline - glyph.face->glyph->bitmapTop;
			for (int y = std::max(0, -top); y < static_cast<int>(bitmap.rows) && top + y < pixelHeight; ++y) {
				const unsigned char* source = bitmap.buffer + static_cast<std::ptrdiff_t>(y) * bitmap.pitch;
				std::uint8_t* target = coverage.data() + static_cast<std::size_t>(top + y) * rowBytes;
				for (int x = std::max(0, -left); x < static_cast<int>(bitmap.width) && left + x < pixelWidth; ++x) {
					std::uint8_t& pixel = target[left + x];
					pixel = static_cast<std::uint8_t>(std::min(255, pixel + source[x]));
				}
			}
		}
	}
	return coloredText(coverage.data(), 1, rowBytes, pixelWidth, pixelHeight, style.color);
}

#endif

}  // namespace

bool textRenderingAvailable() noexcept
{
#if defined(__APPLE__) || defined(_WIN32)
	return true;
#else
	return FreeType::shared() != nullptr && Fontconfig::shared() != nullptr;
#endif
}

std::optional<ImageBuffer> textImage(std::string_view utf8, const TextStyle& style, int padding)
{
	if (utf8.empty() || !(style.size > 0)) {
		return std::nullopt;
	}
	return drawText(linesOf(utf8), style, padding);
}

OFXGRIP_NAMESPACE_END
