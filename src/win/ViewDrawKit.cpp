// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "ViewDrawKit.hpp"

#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

namespace {

using Microsoft::WRL::ComPtr;

/*! The size of the text, in points. The editors lay out for the small system font of macOS. */
constexpr float kFontSize = 11.0f;

/*! The drawing libraries, opened at the first paint. Window thread only. */
struct Factories {
	ComPtr<ID2D1Factory> drawing;
	ComPtr<IDWriteFactory> writing;
	ComPtr<IDWriteTextFormat> font;

	bool ready() const noexcept { return drawing != nullptr && font != nullptr; }
};

Factories& factories()
{
	// Never destroyed: a static destructor would call the libraries while the binary unloads.
	static auto* shared = new Factories();
	return *shared;
}

void releaseFactories()
{
	factories() = Factories();
}

bool openFactories()
{
	Factories& open = factories();
	if (open.ready()) {
		return true;
	}
	win::onWindowRelease(&releaseFactories);
	D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, open.drawing.ReleaseAndGetAddressOf());
	DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(open.writing.ReleaseAndGetAddressOf()));
	if (open.writing != nullptr) {
		open.writing->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, kFontSize, L"", open.font.ReleaseAndGetAddressOf());
	}
	if (open.font != nullptr) {
		open.font->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
	}
	return open.ready();
}

DWORD userSetting(const wchar_t* key, const wchar_t* name, DWORD fallback) noexcept
{
	DWORD value = fallback;
	DWORD size = sizeof value;
	return RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS ? value : fallback;
}

/*! A color stored as 0x??BBGGRR, the layout of COLORREF. */
OverlayColor fromColorRef(DWORD c) noexcept
{
	return {static_cast<float>(GetRValue(c)) / 255.0f, static_cast<float>(GetGValue(c)) / 255.0f, static_cast<float>(GetBValue(c)) / 255.0f, 1.0f};
}

bool highContrast() noexcept
{
	HIGHCONTRASTW setting{};
	setting.cbSize = sizeof setting;
	return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof setting, &setting, 0) && (setting.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

D2D1_COLOR_F native(const OverlayColor& c) noexcept
{
	return D2D1::ColorF(c.r, c.g, c.b, c.a);
}

class Direct2DKit final : public DrawKit {
public:
	/*! `height` is the view's, in points: the content's y goes up and Direct2D's goes down. */
	Direct2DKit(ID2D1RenderTarget& target, ID2D1SolidColorBrush& brush, double height) : target_(target), brush_(brush), height_(height) {}

	OverlayColor standardColor(OverlayColorRole role) override { return win::systemColor(role); }
	void setColor(const OverlayColor& color) override { brush_.SetColor(native(color)); }
	void setLineWidth(float width) override
	{
		width_ = width > 0 ? width : 1.0f;
		style_.Reset();
	}
	void setStipple(OverlayStipple pattern) override
	{
		pattern_ = pattern;
		style_.Reset();
	}
	void lines(const std::vector<Point2D>& points) override
	{
		for (std::size_t i = 0; i + 1 < points.size(); i += 2) {
			target_.DrawLine(at(points[i]), at(points[i + 1]), &brush_, width_, style());
		}
	}
	void lineStrip(const std::vector<Point2D>& points) override { stroke(points, D2D1_FIGURE_END_OPEN); }
	void lineLoop(const std::vector<Point2D>& points) override { stroke(points, D2D1_FIGURE_END_CLOSED); }
	void rectangle(const Point2D& a, const Point2D& b) override { target_.FillRectangle(spanning(a, b), &brush_); }
	void polygon(const std::vector<Point2D>& points) override
	{
		if (const ComPtr<ID2D1PathGeometry> shape = path(points, D2D1_FIGURE_BEGIN_FILLED, D2D1_FIGURE_END_CLOSED)) {
			target_.FillGeometry(shape.Get(), &brush_);
		}
	}
	void ellipse(const Point2D& a, const Point2D& b) override
	{
		const D2D1_RECT_F r = spanning(a, b);
		target_.DrawEllipse(D2D1::Ellipse({(r.left + r.right) / 2, (r.top + r.bottom) / 2}, (r.right - r.left) / 2, (r.bottom - r.top) / 2), &brush_, width_, style());
	}
	void text(const std::string& utf8, const Point2D& position, OverlayTextAlign align) override
	{
		const ComPtr<IDWriteTextLayout> line = layout(utf8);
		if (line == nullptr) {
			return;
		}
		const Point2D size = extent(*line.Get());
		// The lower left corner of the text.
		Point2D origin = position;
		switch (align) {
		case OverlayTextAlign::LeftBottom: break;
		case OverlayTextAlign::CenterBottom: origin.x -= size.x / 2; break;
		case OverlayTextAlign::RightBottom: origin.x -= size.x; break;
		case OverlayTextAlign::LeftTop: origin.y -= size.y; break;
		case OverlayTextAlign::CenterTop: origin = {origin.x - size.x / 2, origin.y - size.y}; break;
		case OverlayTextAlign::RightTop: origin = {origin.x - size.x, origin.y - size.y}; break;
		case OverlayTextAlign::Center: origin = {origin.x - size.x / 2, origin.y - size.y / 2}; break;
		}
		target_.DrawTextLayout(at({origin.x, origin.y + size.y}), line.Get(), &brush_);
	}
	Point2D textSize(const std::string& utf8) override
	{
		const ComPtr<IDWriteTextLayout> line = layout(utf8);
		return line != nullptr ? extent(*line.Get()) : Point2D{0, 0};
	}
	void image(const ImageView& image, const Point2D& a, const Point2D& b) override
	{
		if (!image.valid() || image.desc.components != Components::RGBA || image.desc.depth != BitDepth::UInt8 || image.rowBytes <= 0) {
			return;
		}
		const auto width = static_cast<std::size_t>(image.desc.bounds.width());
		const auto height = static_cast<std::size_t>(image.desc.bounds.height());
		if (std::max(width, height) > target_.GetMaximumBitmapSize()) {
			return;
		}
		// The first row is the bottom one, and a bitmap starts at the top. A bitmap is BGRA.
		std::vector<std::uint8_t> flipped(width * height * 4);
		for (std::size_t y = 0; y < height; ++y) {
			const std::uint8_t* from = image.data + static_cast<std::ptrdiff_t>(height - 1 - y) * image.rowBytes;
			std::uint8_t* to = flipped.data() + y * width * 4;
			for (std::size_t x = 0; x < width; ++x, from += 4, to += 4) {
				to[0] = from[2];
				to[1] = from[1];
				to[2] = from[0];
				to[3] = from[3];
			}
		}
		ComPtr<ID2D1Bitmap> bitmap;
		const D2D1_BITMAP_PROPERTIES layout = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
		const D2D1_SIZE_U size = D2D1::SizeU(static_cast<UINT32>(width), static_cast<UINT32>(height));
		if (SUCCEEDED(target_.CreateBitmap(size, flipped.data(), static_cast<UINT32>(width * 4), layout, bitmap.GetAddressOf()))) {
			target_.DrawBitmap(bitmap.Get(), spanning(a, b));
		}
	}

private:
	D2D1_POINT_2F at(const Point2D& p) const noexcept { return {static_cast<float>(p.x), static_cast<float>(height_ - p.y)}; }
	D2D1_RECT_F spanning(const Point2D& a, const Point2D& b) const noexcept
	{
		const D2D1_POINT_2F p = at(a);
		const D2D1_POINT_2F q = at(b);
		return {std::min(p.x, q.x), std::min(p.y, q.y), std::max(p.x, q.x), std::max(p.y, q.y)};
	}
	static Point2D extent(IDWriteTextLayout& line)
	{
		DWRITE_TEXT_METRICS metrics{};
		line.GetMetrics(&metrics);
		return {metrics.widthIncludingTrailingWhitespace, metrics.height};
	}
	static ComPtr<IDWriteTextLayout> layout(const std::string& utf8)
	{
		const std::wstring text = win::wide(utf8);
		ComPtr<IDWriteTextLayout> line;
		factories().writing->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), factories().font.Get(), 0, 0, line.GetAddressOf());
		return line;
	}
	static ComPtr<ID2D1PathGeometry> path(const std::vector<Point2D>& points, D2D1_FIGURE_BEGIN begin, D2D1_FIGURE_END end, double height)
	{
		ComPtr<ID2D1PathGeometry> shape;
		ComPtr<ID2D1GeometrySink> sink;
		if (points.size() < 2 || FAILED(factories().drawing->CreatePathGeometry(shape.GetAddressOf())) || FAILED(shape->Open(sink.GetAddressOf()))) {
			return nullptr;
		}
		std::vector<D2D1_POINT_2F> corners;
		corners.reserve(points.size());
		for (const Point2D& p : points) {
			corners.push_back({static_cast<float>(p.x), static_cast<float>(height - p.y)});
		}
		sink->SetFillMode(D2D1_FILL_MODE_WINDING);
		sink->BeginFigure(corners.front(), begin);
		sink->AddLines(corners.data() + 1, static_cast<UINT32>(corners.size() - 1));
		sink->EndFigure(end);
		return SUCCEEDED(sink->Close()) ? shape : nullptr;
	}
	ComPtr<ID2D1PathGeometry> path(const std::vector<Point2D>& points, D2D1_FIGURE_BEGIN begin, D2D1_FIGURE_END end) const { return path(points, begin, end, height_); }
	void stroke(const std::vector<Point2D>& points, D2D1_FIGURE_END end)
	{
		if (const ComPtr<ID2D1PathGeometry> shape = path(points, D2D1_FIGURE_BEGIN_HOLLOW, end)) {
			target_.DrawGeometry(shape.Get(), &brush_, width_, style());
		}
	}
	/*! The dashes and the joins, made again after the width or the pattern changes. */
	ID2D1StrokeStyle* style()
	{
		if (style_ != nullptr) {
			return style_.Get();
		}
		std::vector<float> lengths;
		switch (pattern_) {
		case OverlayStipple::Solid: break;
		case OverlayStipple::Dot: lengths = {2, 2}; break;
		case OverlayStipple::Dash: lengths = {4, 4}; break;
		case OverlayStipple::AltDash: lengths = {8, 4}; break;
		case OverlayStipple::DotDash: lengths = {2, 2, 6, 2}; break;
		}
		// Direct2D counts a dash in line widths.
		for (float& length : lengths) {
			length /= width_;
		}
		D2D1_STROKE_STYLE_PROPERTIES properties = D2D1::StrokeStyleProperties();
		properties.lineJoin = D2D1_LINE_JOIN_ROUND;
		properties.dashStyle = lengths.empty() ? D2D1_DASH_STYLE_SOLID : D2D1_DASH_STYLE_CUSTOM;
		factories().drawing->CreateStrokeStyle(properties, lengths.empty() ? nullptr : lengths.data(), static_cast<UINT32>(lengths.size()), style_.GetAddressOf());
		return style_.Get();
	}

	ID2D1RenderTarget& target_;
	ID2D1SolidColorBrush& brush_;
	double height_;
	float width_{1};
	OverlayStipple pattern_{OverlayStipple::Solid};
	ComPtr<ID2D1StrokeStyle> style_;
};

}  // namespace

namespace win {

bool prefersDark() noexcept
{
	return userSetting(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", 1) == 0;
}

OverlayColor systemColor(OverlayColorRole role) noexcept
{
	const bool contrast = highContrast();
	const bool dark = !contrast && prefersDark();
	switch (role) {
	case OverlayColorRole::Background: return contrast ? fromColorRef(GetSysColor(COLOR_WINDOW)) : dark ? OverlayColor{0.125f, 0.125f, 0.125f, 1} : OverlayColor{0.953f, 0.953f, 0.953f, 1};
	case OverlayColorRole::Active:
	case OverlayColorRole::Selected:
		return fromColorRef(contrast ? GetSysColor(COLOR_HIGHLIGHT) : userSetting(L"Software\\Microsoft\\Windows\\DWM", L"AccentColor", RGB(0, 120, 215)));
	case OverlayColorRole::Deselected: return contrast ? fromColorRef(GetSysColor(COLOR_GRAYTEXT)) : dark ? OverlayColor{1, 1, 1, 0.6f} : OverlayColor{0, 0, 0, 0.6f};
	case OverlayColorRole::MarqueeForeground: return {1, 1, 1, 1};
	case OverlayColorRole::MarqueeBackground: return {0, 0, 0, 0.5f};
	case OverlayColorRole::Text: return contrast ? fromColorRef(GetSysColor(COLOR_WINDOWTEXT)) : dark ? OverlayColor{1, 1, 1, 1} : OverlayColor{0, 0, 0, 0.9f};
	}
	return {};
}

void fillBackground(HDC context, const RECT& area) noexcept
{
	const OverlayColor c = systemColor(OverlayColorRole::Background);
	SetDCBrushColor(context, RGB(std::lround(c.r * 255), std::lround(c.g * 255), std::lround(c.b * 255)));
	FillRect(context, &area, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

struct ViewPainter::Target {
	ComPtr<ID2D1DCRenderTarget> surface;
	ComPtr<ID2D1SolidColorBrush> brush;

	bool open()
	{
		if (surface != nullptr && brush != nullptr) {
			return true;
		}
		const D2D1_RENDER_TARGET_PROPERTIES properties =
			D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
		return SUCCEEDED(factories().drawing->CreateDCRenderTarget(&properties, surface.ReleaseAndGetAddressOf())) &&
		       SUCCEEDED(surface->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), brush.ReleaseAndGetAddressOf()));
	}
};

ViewPainter::ViewPainter() : target_(std::make_unique<Target>()) {}

ViewPainter::~ViewPainter() = default;

void ViewPainter::paint(HDC context, const RECT& area, double pixelsPerPoint, ViewContent& content)
{
	if (IsRectEmpty(&area)) {
		return;
	}
	if (!openFactories() || !target_->open() || FAILED(target_->surface->BindDC(context, &area))) {
		*target_ = {};
		fillBackground(context, area);
		return;
	}
	ID2D1DCRenderTarget& surface = *target_->surface.Get();
	const auto dpi = static_cast<float>(pixelsPerPoint * USER_DEFAULT_SCREEN_DPI);
	surface.SetDpi(dpi, dpi);
	surface.BeginDraw();
	surface.Clear(native(systemColor(OverlayColorRole::Background)));
	target_->brush->SetColor(D2D1::ColorF(D2D1::ColorF::White));
	Direct2DKit kit(surface, *target_->brush.Get(), (area.bottom - area.top) / pixelsPerPoint);
	try {
		content.draw(kit);
	} catch (...) {
		// The frame still has to end. The view shows what was drawn so far.
	}
	if (FAILED(surface.EndDraw())) {
		*target_ = {};
	}
}

}  // namespace win

OFXGRIP_NAMESPACE_END
