// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Windows view, driven by messages and drawn into memory.
#include "WinTestHost.hpp"

#include <ContentView.hpp>

#include <ofxgrip/core/CurveEditor.hpp>
#include <ofxgrip/core/LiveImage.hpp>
#include <ofxgrip/core/ViewContent.hpp>

#include <gtest/gtest.h>

#include <commctrl.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

using namespace ofxgrip;

namespace {

/*! A view's pixels, from the top row down. */
struct Picture {
	int width{0};
	int height{0};
	std::vector<std::uint32_t> pixels;

	/*! The color at a position in points from the lower left. */
	std::array<int, 3> at(double x, double y) const
	{
		const std::uint32_t p = pixels[static_cast<std::size_t>(height - 1 - static_cast<int>(y)) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
		return {static_cast<int>((p >> 16) & 0xFF), static_cast<int>((p >> 8) & 0xFF), static_cast<int>(p & 0xFF)};
	}
};

Picture rendered(HWND view)
{
	RECT r{};
	GetClientRect(view, &r);
	Picture picture{r.right, r.bottom, std::vector<std::uint32_t>(static_cast<std::size_t>(r.right) * static_cast<std::size_t>(r.bottom))};
	BITMAPINFO info{};
	info.bmiHeader = {sizeof(BITMAPINFOHEADER), r.right, -r.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
	void* bits = nullptr;
	const HDC context = CreateCompatibleDC(nullptr);
	const HBITMAP bitmap = CreateDIBSection(context, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
	const HGDIOBJ before = SelectObject(context, bitmap);
	SendMessageW(view, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(context), PRF_CLIENT);
	GdiFlush();
	std::copy_n(static_cast<const std::uint32_t*>(bits), picture.pixels.size(), picture.pixels.begin());
	SelectObject(context, before);
	DeleteObject(bitmap);
	DeleteDC(context);
	return picture;
}

class RecordingContent final : public ViewContent {
public:
	void draw(DrawKit& kit) override
	{
		++draws;
		kit.setColor({1, 0, 0, 1});
		kit.rectangle({0, 0}, {20, 10});
		textExtent = kit.textSize("Quadrilateral");
	}
	void mouseDown(const ViewMouse& mouse) override { downs.push_back(mouse); }
	void mouseDragged(const ViewMouse& mouse) override { drags.push_back(mouse); }
	void mouseUp(const ViewMouse& mouse) override { ups.push_back(mouse); }
	void mouseMoved(const ViewMouse& mouse) override { moves.push_back(mouse); }
	void mouseExited() override { ++exits; }
	bool keyDown(int keySymbol, OverlayModifiers) override
	{
		keys.push_back(keySymbol);
		return true;
	}
	bool scrolled(const Point2D& position, const Point2D& distance) override
	{
		scrolls.emplace_back(position, distance);
		return true;
	}
	std::string toolTip() const override { return tip; }

	std::vector<std::pair<Point2D, Point2D>> scrolls;
	int draws{0};
	int exits{0};
	Point2D textExtent;
	std::vector<ViewMouse> downs, drags, ups, moves;
	std::vector<int> keys;
	std::string tip;
};

/*! A ramp from black to white over green. */
class RampContent final : public ViewContent {
public:
	explicit RampContent(const RectD& r) : ramp(r) {}
	void draw(DrawKit& kit) override
	{
		kit.setColor({0, 1, 0, 1});
		kit.rectangle({0, 0}, {size().width, size().height});
		drawRamp(kit, ramp, [](double at) { const auto tone = static_cast<float>(at); return OverlayColor{tone, tone, tone, 1}; });
	}

	RectD ramp;
};

class WinContentViewTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		held = makeContentView(content, {200, 100});
		view = static_cast<HWND>(held.get());
		ASSERT_NE(view, nullptr);
	}
	/*! A mouse message at a position in points from the lower left. */
	static void mouse(HWND to, UINT message, const Point2D& at, WPARAM keys = 0)
	{
		RECT r{};
		GetClientRect(to, &r);
		SendMessageW(to, message, keys, MAKELPARAM(static_cast<int>(at.x), r.bottom - static_cast<int>(at.y)));
	}

	WinTestHost host;
	std::shared_ptr<RecordingContent> content{std::make_shared<RecordingContent>()};
	NativeView held;
	HWND view{nullptr};
};

BOOL CALLBACK findTip(HWND window, LPARAM found)
{
	wchar_t name[64]{};
	GetClassNameW(window, name, 64);
	if (std::wstring(name) == TOOLTIPS_CLASSW) {
		*reinterpret_cast<HWND*>(found) = window;
		return FALSE;
	}
	return TRUE;
}

HWND tipWindow()
{
	HWND found = nullptr;
	EnumThreadWindows(GetCurrentThreadId(), &findTip, reinterpret_cast<LPARAM>(&found));
	return found;
}

}  // namespace

TEST_F(WinContentViewTest, TheContentFollowsTheViewsSize)
{
	EXPECT_EQ(content->size(), (WindowSize{200, 100}));
	SetWindowPos(view, nullptr, 0, 0, 300, 150, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	EXPECT_EQ(content->size(), (WindowSize{300, 150}));
}

TEST_F(WinContentViewTest, TheOriginIsAtTheLowerLeft)
{
	const Picture picture = rendered(view);
	EXPECT_EQ(picture.at(10, 5), (std::array<int, 3>{255, 0, 0}));
	EXPECT_NE(picture.at(10, 15), (std::array<int, 3>{255, 0, 0}));
	EXPECT_NE(picture.at(10, 95), (std::array<int, 3>{255, 0, 0}));
	EXPECT_NE(picture.at(30, 5), (std::array<int, 3>{255, 0, 0}));
}

TEST_F(WinContentViewTest, ARampHidesWhatLiesBehindIt)
{
	for (const RectD& ramp : {RectD{10, 20, 553, 60}, RectD{10, 20, 350, 30}, RectD{10.25, 20.5, 353.7, 60.5}}) {
		const NativeView wide = makeContentView(std::make_shared<RampContent>(ramp), {600, 100});
		const Picture picture = rendered(static_cast<HWND>(wide.get()));
		const int left = static_cast<int>(std::ceil(ramp.x1));
		const int right = static_cast<int>(ramp.x2) - 1;
		const int bottom = static_cast<int>(std::ceil(ramp.y1));
		const int top = static_cast<int>(ramp.y2) - 1;
		for (const int y : {bottom, (bottom + top) / 2, top}) {
			int before = 0;
			for (int x = left; x <= right; ++x) {
				const std::array<int, 3> color = picture.at(x, y);
				ASSERT_NEAR(color[1], color[0], 1) << "width " << ramp.x2 - ramp.x1 << " at " << x << "," << y;
				ASSERT_NEAR(color[2], color[0], 1) << "width " << ramp.x2 - ramp.x1 << " at " << x << "," << y;
				ASSERT_GE(color[0], before) << "width " << ramp.x2 - ramp.x1 << " at " << x << "," << y;
				before = color[0];
			}
			EXPECT_LE(picture.at(left, y)[0], 2);
			EXPECT_GE(picture.at(right, y)[0], 253);
			EXPECT_EQ(picture.at(left - 2, y), (std::array<int, 3>{0, 255, 0}));
			EXPECT_EQ(picture.at(right + 3, y), (std::array<int, 3>{0, 255, 0}));
		}
	}
}

TEST_F(WinContentViewTest, AWheelScrollsInPoints)
{
	POINT corner{0, 0};
	ClientToScreen(view, &corner);
	// 30 from the left and 40 above the lower edge.
	const LPARAM at = MAKELPARAM(corner.x + 30, corner.y + 60);
	SendMessageW(view, WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(WHEEL_DELTA)), at);
	SendMessageW(view, WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(-WHEEL_DELTA / 2)), at);
	SendMessageW(view, WM_MOUSEHWHEEL, MAKEWPARAM(0, static_cast<WORD>(WHEEL_DELTA)), at);
	ASSERT_EQ(content->scrolls.size(), 3u);
	EXPECT_EQ(content->scrolls[0].first, (Point2D{30, 40}));
	UINT lines = 0;
	SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
	EXPECT_GE(content->scrolls[0].second.y, lines > 0 ? 16 : 0);
	EXPECT_EQ(content->scrolls[1].second.y, -content->scrolls[0].second.y / 2);
	EXPECT_EQ(content->scrolls[0].second.x, 0);
	EXPECT_LE(content->scrolls[2].second.x, 0);
	EXPECT_EQ(content->scrolls[2].second.y, 0);
}

TEST_F(WinContentViewTest, TextIsMeasured)
{
	rendered(view);
	EXPECT_GT(content->textExtent.x, 30);
	EXPECT_LT(content->textExtent.x, 90);
	EXPECT_GT(content->textExtent.y, 8);
	EXPECT_LT(content->textExtent.y, 18);
}

TEST_F(WinContentViewTest, MouseEventsCarryThePositionTheModifiersAndTheClicks)
{
	mouse(view, WM_LBUTTONDOWN, {30, 40}, MK_LBUTTON);
	mouse(view, WM_LBUTTONUP, {30, 40});
	mouse(view, WM_LBUTTONDBLCLK, {30, 40}, MK_LBUTTON | MK_CONTROL);
	mouse(view, WM_MOUSEMOVE, {50, -60}, MK_LBUTTON | MK_SHIFT);
	mouse(view, WM_LBUTTONUP, {50, 60}, MK_CONTROL);
	ASSERT_EQ(content->downs.size(), 2u);
	EXPECT_EQ(content->downs[0].position, (Point2D{30, 40}));
	EXPECT_EQ(content->downs[0].clicks, 1);
	EXPECT_EQ(content->downs[1].clicks, 2);
	EXPECT_TRUE(content->downs[1].modifiers.isDeleteClick());
	ASSERT_EQ(content->drags.size(), 1u);
	EXPECT_EQ(content->drags[0].position, (Point2D{50, -60}));
	EXPECT_TRUE(content->drags[0].modifiers.isConstrain());
	ASSERT_EQ(content->ups.size(), 2u);
	EXPECT_EQ(content->ups[1].clicks, 2);
	EXPECT_NE(GetCapture(), view);
}

TEST_F(WinContentViewTest, AMoveWithoutAButtonHoversAndLeaves)
{
	mouse(view, WM_MOUSEMOVE, {5, 6});
	SendMessageW(view, WM_MOUSELEAVE, 0, 0);
	ASSERT_EQ(content->moves.size(), 1u);
	EXPECT_EQ(content->moves[0].position, (Point2D{5, 6}));
	EXPECT_TRUE(content->drags.empty());
	EXPECT_EQ(content->exits, 1);
}

TEST_F(WinContentViewTest, ADragEndsWhenAnotherWindowTakesTheMouse)
{
	mouse(view, WM_LBUTTONDOWN, {30, 40}, MK_LBUTTON);
	mouse(view, WM_MOUSEMOVE, {60, 50}, MK_LBUTTON);
	SendMessageW(view, WM_CAPTURECHANGED, 0, 0);
	mouse(view, WM_LBUTTONUP, {70, 50});
	ASSERT_EQ(content->ups.size(), 1u);
	EXPECT_EQ(content->ups[0].position, (Point2D{60, 50}));
}

TEST_F(WinContentViewTest, TheDeleteKeysArriveAsKeySymbols)
{
	SendMessageW(view, WM_KEYDOWN, VK_BACK, 0);
	SendMessageW(view, WM_CHAR, 8, 0);
	SendMessageW(view, WM_KEYDOWN, VK_DELETE, 0);
	SendMessageW(view, WM_KEYDOWN, 'A', 0);
	SendMessageW(view, WM_CHAR, 'a', 0);
	EXPECT_EQ(content->keys, (std::vector<int>{kOverlayKeyBackSpace, kOverlayKeyDelete, 'a'}));
}

TEST_F(WinContentViewTest, AClickTakesTheKeyboardFromTheHost)
{
	const auto window = makeNativeWindow({"", {200, 100}, std::nullopt}, nullptr);
	ASSERT_NE(window, nullptr);
	window->setContent(held);
	window->show();
	EXPECT_NE(GetFocus(), view);
	mouse(view, WM_LBUTTONDOWN, {5, 5}, MK_LBUTTON);
	mouse(view, WM_LBUTTONUP, {5, 5});
	EXPECT_EQ(GetFocus(), view);
}

TEST_F(WinContentViewTest, TheMenuKeepsDisabledRowsAndSeparators)
{
	const HMENU menu = win::makeViewMenu({{"Delete", false, {}}, {"", true, {}}, {"Fit & Reset", true, {}}});
	ASSERT_EQ(GetMenuItemCount(menu), 3);
	EXPECT_NE(GetMenuState(menu, 0, MF_BYPOSITION) & MF_GRAYED, 0u);
	EXPECT_NE(GetMenuState(menu, 1, MF_BYPOSITION) & MF_SEPARATOR, 0u);
	EXPECT_EQ(GetMenuState(menu, 2, MF_BYPOSITION) & MF_GRAYED, 0u);
	EXPECT_EQ(GetMenuItemID(menu, 2), 3u);
	wchar_t title[32]{};
	GetMenuStringW(menu, 2, title, 32, MF_BYPOSITION);
	EXPECT_EQ(std::wstring(title), L"Fit && Reset");
	DestroyMenu(menu);
}

TEST_F(WinContentViewTest, TheToolTipFollowsEachDraw)
{
	const auto window = makeNativeWindow({"", {200, 100}, std::nullopt}, nullptr);
	ASSERT_NE(window, nullptr);
	window->setContent(held);
	content->tip = "0.50, 0.50";
	SendMessageW(view, WM_PAINT, 0, 0);
	const HWND tip = tipWindow();
	ASSERT_NE(tip, nullptr);
	const auto text = [&] {
		wchar_t buffer[64]{};
		TTTOOLINFOW tool{};
		tool.cbSize = TTTOOLINFOW_V1_SIZE;
		tool.hwnd = view;
		tool.uId = reinterpret_cast<UINT_PTR>(view);
		tool.lpszText = buffer;
		SendMessageW(tip, TTM_GETTEXTW, 64, reinterpret_cast<LPARAM>(&tool));
		return std::wstring(buffer);
	};
	EXPECT_EQ(text(), L"0.50, 0.50");
	content->tip = "0.60";
	SendMessageW(view, WM_PAINT, 0, 0);
	EXPECT_EQ(text(), L"0.60");
	content->tip.clear();
	SendMessageW(view, WM_PAINT, 0, 0);
	EXPECT_FALSE(IsWindow(tip));
}

TEST_F(WinContentViewTest, TheContentOutlivesTheViewSafely)
{
	held.reset();
	EXPECT_FALSE(IsWindow(view));
	ASSERT_TRUE(content->invalidate);
	content->invalidate();
}

TEST_F(WinContentViewTest, AnotherThreadMayDropTheView)
{
	std::thread([&] { held.reset(); }).join();
	WinTestHost::runMessages();
	EXPECT_FALSE(IsWindow(view));
}

TEST_F(WinContentViewTest, AHandlerMayDropTheView)
{
	class Closing final : public ViewContent {
	public:
		void draw(DrawKit&) override {}
		void mouseDown(const ViewMouse&) override { drop(); }
		std::function<void()> drop;
	};
	NativeView own;
	{
		const auto closing = std::make_shared<Closing>();
		closing->drop = [&] { own.reset(); };
		own = makeContentView(closing, {10, 10});
	}
	const auto window = static_cast<HWND>(own.get());
	mouse(window, WM_LBUTTONDOWN, {5, 5}, MK_LBUTTON);
	EXPECT_FALSE(IsWindow(window));
}

TEST_F(WinContentViewTest, NoViewIsMadeWithoutAContentOrOffTheWindowThread)
{
	EXPECT_EQ(makeContentView(nullptr, {10, 10}), nullptr);
	NativeView other;
	std::thread([&] { other = makeContentView(content, {10, 10}); }).join();
	EXPECT_EQ(other, nullptr);
}

TEST_F(WinContentViewTest, ACurveIsEditedThroughTheView)
{
	const auto editor = std::make_shared<CurveEditor>();
	const NativeView wrapped = makeContentView(editor, {208, 108});
	const auto strip = static_cast<HWND>(wrapped.get());
	ASSERT_NE(strip, nullptr);
	int commits = 0;
	editor->onCommit = [&](const CurveData&) { ++commits; };
	const Point2D at = editor->viewPoint({0.25, 0.75});
	mouse(strip, WM_LBUTTONDOWN, at, MK_LBUTTON);
	mouse(strip, WM_LBUTTONUP, at);
	EXPECT_EQ(editor->curve().points().size(), 3u);
	EXPECT_EQ(commits, 1);
	// The unselected end point is a white disc on the strip's dark base.
	const Point2D end = editor->viewPoint({0, 0});
	EXPECT_GT(rendered(strip).at(end.x, end.y)[1], 230);
}

// ---- Live images --------------------------------------------------------------------------------

namespace {

/*! A 2 by 2 image: red and green in the bottom row, blue and clear in the top one. */
ImageBuffer fourPixels()
{
	ImageDesc desc;
	desc.bounds = {0, 0, 2, 2};
	desc.depth = BitDepth::UInt8;
	ImageBuffer buffer(desc);
	const ImageView view = buffer.view();
	const auto set = [&](int x, int y, std::array<std::uint8_t, 4> color) { std::copy(color.begin(), color.end(), view.pixel(x, y)); };
	set(0, 0, {255, 0, 0, 255});
	set(1, 0, {0, 255, 0, 255});
	set(0, 1, {0, 0, 255, 255});
	set(1, 1, {0, 0, 0, 0});
	return buffer;
}

class WinLiveImageViewTest : public WinContentViewTest {
protected:
	void SetUp() override
	{
		live = std::make_shared<LiveImageView>(feed, LiveImageStyle{{}, false, false});
		held = makeContentView(live, {112, 112});
		view = static_cast<HWND>(held.get());
		ASSERT_NE(view, nullptr);
		window = makeNativeWindow({"", {112, 112}, std::nullopt}, nullptr);
		ASSERT_NE(window, nullptr);
	}

	std::shared_ptr<LiveImageFeed> feed{std::make_shared<LiveImageFeed>(1)};
	std::shared_ptr<LiveImageView> live;
	std::unique_ptr<NativeWindow> window;
};

}  // namespace

TEST_F(WinLiveImageViewTest, TheFeedIsWatchedWhileTheViewIsInAWindow)
{
	const ImageBuffer image = fourPixels();
	EXPECT_FALSE(feed->publish(0, image.view()));
	window->setContent(held);
	EXPECT_TRUE(feed->watched());
	EXPECT_TRUE(feed->publish(0, image.view()));
	window->setContent(nullptr);
	EXPECT_FALSE(feed->watched());
}

TEST_F(WinLiveImageViewTest, TheFirstRowIsAtTheBottom)
{
	window->setContent(held);
	const ImageBuffer image = fourPixels();
	ASSERT_TRUE(feed->publish(0, image.view()));
	const Picture drawn = rendered(view);
	EXPECT_GT(drawn.at(28, 28)[0], 200);
	EXPECT_LT(drawn.at(28, 28)[2], 80);
	EXPECT_GT(drawn.at(84, 28)[1], 200);
	EXPECT_GT(drawn.at(28, 84)[2], 200);
	EXPECT_LT(drawn.at(84, 84)[2], 80);
}

TEST_F(WinLiveImageViewTest, ManyPublishesFromARenderThreadAskForOneRedrawOnTheWindowThread)
{
	window->setContent(held);
	WinTestHost::runMessages();
	int redraws = 0;
	bool onThread = true;
	live->invalidate = [&] {
		++redraws;
		onThread = onThread && isWindowThread();
	};
	const ImageBuffer image = fourPixels();
	std::thread([&] {
		for (int i = 0; i < 50; ++i) {
			EXPECT_TRUE(feed->publish(0, image.view()));
		}
	}).join();
	EXPECT_EQ(redraws, 0);
	WinTestHost::runMessages();
	EXPECT_EQ(redraws, 1);
	EXPECT_TRUE(onThread);
	EXPECT_TRUE(feed->publish(0, image.view()));
	WinTestHost::runMessages();
	EXPECT_EQ(redraws, 2);
}

TEST_F(WinLiveImageViewTest, AViewThatGoesAwayBeforeItsRedrawIsSafe)
{
	window->setContent(held);
	const ImageBuffer image = fourPixels();
	ASSERT_TRUE(feed->publish(0, image.view()));
	window->setContent(nullptr);
	held.reset();
	live.reset();
	WinTestHost::runMessages();
	EXPECT_FALSE(feed->watched());
}
