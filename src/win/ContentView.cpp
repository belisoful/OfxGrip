// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Windows view that shows a ViewContent: a child window drawn through Direct2D.
#include "ContentView.hpp"
#include "ViewDrawKit.hpp"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cwctype>
#include <optional>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr UINT kDestroy = WM_APP + 1;
constexpr int kTipWidth = 400;

UINT parentChangedMessage() noexcept
{
	static const UINT message = RegisterWindowMessageW(L"OfxGrip.ViewParentChanged");
	return message;
}

/*! The view's window, shared with everything that may outlive it. Null once it is destroyed. */
using ViewHandle = std::shared_ptr<std::atomic<HWND>>;

struct ViewState {
	/*! What makeWin32ContentView holds. The window procedure clears it. */
	ViewHandle handle;
	std::shared_ptr<ViewContent> content;
	win::ViewPainter painter;
	bool inWindow{false};
	bool tracking{false};
	/*! The last position of a drag with the left button, while it lasts. */
	std::optional<ViewMouse> drag;
	HWND tip{nullptr};
	std::wstring tipText;
};

OverlayModifiers modifiersNow() noexcept
{
	OverlayModifiers modifiers;
	modifiers.set(OverlayModifier::Shift, GetKeyState(VK_SHIFT) < 0);
	modifiers.set(OverlayModifier::Control, GetKeyState(VK_CONTROL) < 0);
	modifiers.set(OverlayModifier::Alt, GetKeyState(VK_MENU) < 0);
	return modifiers;
}

Point2D positionOf(HWND window, POINT at) noexcept
{
	RECT r{};
	GetClientRect(window, &r);
	const double scale = win::pixelsPerPoint(window);
	return {at.x / scale, (r.bottom - at.y) / scale};
}

ViewMouse mouseOf(HWND window, WPARAM wParam, LPARAM lParam, int clicks) noexcept
{
	OverlayModifiers modifiers = modifiersNow();
	modifiers.set(OverlayModifier::Shift, (wParam & MK_SHIFT) != 0);
	modifiers.set(OverlayModifier::Control, (wParam & MK_CONTROL) != 0);
	return {positionOf(window, {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}), modifiers, clicks};
}

void updateSize(ViewState& state, HWND window)
{
	RECT r{};
	GetClientRect(window, &r);
	const double scale = win::pixelsPerPoint(window);
	state.content->setSize({r.right / scale, r.bottom / scale});
}

void removeTip(ViewState& state) noexcept
{
	if (state.tip != nullptr) {
		DestroyWindow(std::exchange(state.tip, nullptr));
	}
	state.tipText.clear();
}

/*! Shows the content's tooltip through the system's tooltip control. */
void updateTip(ViewState& state, HWND window)
{
	std::wstring text = win::wide(state.content->toolTip());
	if (text == state.tipText) {
		return;
	}
	if (text.empty() || !state.inWindow) {
		removeTip(state);
		return;
	}
	state.tipText = std::move(text);
	TTTOOLINFOW tool{};
	// The first version's size, which every version of the control takes.
	tool.cbSize = TTTOOLINFOW_V1_SIZE;
	tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
	tool.hwnd = window;
	tool.uId = reinterpret_cast<UINT_PTR>(window);
	tool.lpszText = state.tipText.data();
	if (state.tip != nullptr) {
		SendMessageW(state.tip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&tool));
		return;
	}
	INITCOMMONCONTROLSEX classes{sizeof classes, ICC_BAR_CLASSES};
	InitCommonControlsEx(&classes);
	state.tip = CreateWindowExW(0, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
	                            GetAncestor(window, GA_ROOT), nullptr, win::thisModule(), nullptr);
	if (state.tip != nullptr) {
		SendMessageW(state.tip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
		SendMessageW(state.tip, TTM_SETMAXTIPWIDTH, 0, kTipWidth);
	}
}

void updateParent(ViewState& state, HWND window, bool inWindow)
{
	if (state.inWindow == inWindow) {
		return;
	}
	state.inWindow = inWindow;
	if (!inWindow) {
		removeTip(state);
	}
	state.content->movedToWindow(inWindow);
	InvalidateRect(window, nullptr, FALSE);
}

/*! The OpenFX symbol of a key that types no character, or 0. */
int symbolOf(WPARAM key) noexcept
{
	switch (key) {
	case VK_BACK: return kOverlayKeyBackSpace;
	case VK_DELETE: return kOverlayKeyDelete;
	case VK_TAB: return kOverlayKeyTab;
	case VK_RETURN: return kOverlayKeyReturn;
	case VK_ESCAPE: return kOverlayKeyEscape;
	case VK_HOME: return kOverlayKeyHome;
	case VK_LEFT: return kOverlayKeyLeft;
	case VK_UP: return kOverlayKeyUp;
	case VK_RIGHT: return kOverlayKeyRight;
	case VK_DOWN: return kOverlayKeyDown;
	case VK_PRIOR: return kOverlayKeyPageUp;
	case VK_NEXT: return kOverlayKeyPageDown;
	case VK_END: return kOverlayKeyEnd;
	default: return 0;
	}
}

/*! The symbol of a key press. With Control or Alt down, a character key types no character. */
int pressedSymbol(WPARAM key, const OverlayModifiers& modifiers) noexcept
{
	if (const int symbol = symbolOf(key); symbol != 0) {
		return symbol;
	}
	// Both together are AltGr, which types.
	if (modifiers.has(OverlayModifier::Control) == modifiers.has(OverlayModifier::Alt)) {
		return 0;
	}
	// The top bit marks a dead key.
	const UINT character = MapVirtualKeyW(static_cast<UINT>(key), MAPVK_VK_TO_CHAR) & 0x7FFFFFFF;
	return static_cast<int>(std::towlower(static_cast<wint_t>(character)));
}

void showMenu(ViewState& state, HWND window, LPARAM lParam)
{
	POINT at{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
	if (at.x == -1 && at.y == -1) {
		// From the keyboard.
		RECT r{};
		GetClientRect(window, &r);
		at = {r.right / 2, r.bottom / 2};
	} else {
		ScreenToClient(window, &at);
	}
	const std::vector<ViewMenuItem> rows = state.content->menu(positionOf(window, at));
	if (rows.empty()) {
		return;
	}
	const HMENU menu = win::makeViewMenu(rows);
	ClientToScreen(window, &at);
	const int picked = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, at.x, at.y, window, nullptr);
	DestroyMenu(menu);
	if (picked > 0 && static_cast<std::size_t>(picked) <= rows.size()) {
		if (const std::function<void()>& action = rows[static_cast<std::size_t>(picked) - 1].action) {
			action();
		}
	}
}

/*! Ends a drag. The capture goes first, because the content may open a dialog. */
void endDrag(ViewState& state, const ViewMouse& mouse)
{
	state.drag.reset();
	ReleaseCapture();
	state.content->mouseUp(mouse);
}

/*! The distance of one wheel message in points. */
double wheelDistance(WPARAM wParam, UINT setting, double unit) noexcept
{
	UINT steps = 3;
	SystemParametersInfoW(setting, 0, &steps, 0);
	// The setting may ask for a page a step.
	return GET_WHEEL_DELTA_WPARAM(wParam) / static_cast<double>(WHEEL_DELTA) * std::min<UINT>(steps, 20) * unit;
}

LRESULT handleView(ViewState& state, HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	ViewContent& content = *state.content;
	if (message == parentChangedMessage()) {
		updateParent(state, window, GetAncestor(window, GA_PARENT) != win::serviceWindow());
		return 0;
	}
	switch (message) {
	case WM_SIZE:
	case WM_DPICHANGED_AFTERPARENT:
		updateSize(state, window);
		InvalidateRect(window, nullptr, FALSE);
		return 0;
	case WM_ERASEBKGND: return 1;
	case WM_PAINT: {
		PAINTSTRUCT paint{};
		const HDC context = BeginPaint(window, &paint);
		RECT r{};
		GetClientRect(window, &r);
		state.painter.paint(context, r, win::pixelsPerPoint(window), content);
		EndPaint(window, &paint);
		updateTip(state, window);
		return 0;
	}
	case WM_PRINTCLIENT: {
		RECT r{};
		GetClientRect(window, &r);
		state.painter.paint(reinterpret_cast<HDC>(wParam), r, win::pixelsPerPoint(window), content);
		return 0;
	}
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK: {
		// The view takes the keyboard, so the Delete key meant for a selected point never reaches
		// the host.
		SetFocus(window);
		SetCapture(window);
		const ViewMouse mouse = mouseOf(window, wParam, lParam, message == WM_LBUTTONDBLCLK ? 2 : 1);
		state.drag = mouse;
		content.mouseDown(mouse);
		return 0;
	}
	case WM_MOUSEMOVE: {
		if (state.drag) {
			const int clicks = state.drag->clicks;
			ViewMouse mouse = mouseOf(window, wParam, lParam, 1);
			state.drag = mouse;
			state.drag->clicks = clicks;
			content.mouseDragged(mouse);
			return 0;
		}
		if (!state.tracking) {
			TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, window, 0};
			state.tracking = TrackMouseEvent(&track) != FALSE;
		}
		if ((wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)) == 0) {
			content.mouseMoved(mouseOf(window, wParam, lParam, 0));
		}
		return 0;
	}
	case WM_LBUTTONUP:
		if (state.drag) {
			endDrag(state, mouseOf(window, wParam, lParam, state.drag->clicks));
		}
		return 0;
	case WM_CAPTURECHANGED:
		// Another window took the mouse, and the button's release goes there.
		if (state.drag) {
			endDrag(state, *state.drag);
		}
		return 0;
	case WM_MOUSELEAVE:
		state.tracking = false;
		content.mouseExited();
		return 0;
	case WM_MOUSEWHEEL:
	case WM_MOUSEHWHEEL: {
		constexpr double line = 16;
		POINT at{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
		ScreenToClient(window, &at);
		// A wheel tilted to the right counts up, and that shows what lies to the right.
		const Point2D distance = message == WM_MOUSEWHEEL ? Point2D{0, wheelDistance(wParam, SPI_GETWHEELSCROLLLINES, line)} : Point2D{-wheelDistance(wParam, SPI_GETWHEELSCROLLCHARS, line), 0};
		if (content.scrolled(positionOf(window, at), distance)) {
			return 0;
		}
		break;
	}
	case WM_CONTEXTMENU:
		showMenu(state, window, lParam);
		return 0;
	case WM_KEYDOWN:
	case WM_SYSKEYDOWN: {
		const OverlayModifiers modifiers = modifiersNow();
		if (const int symbol = pressedSymbol(wParam, modifiers); symbol != 0 && content.keyDown(symbol, modifiers)) {
			return 0;
		}
		break;
	}
	case WM_CHAR:
		// The rest arrived as key presses.
		if (wParam >= 0x20 && wParam != 0x7F && content.keyDown(static_cast<int>(wParam), modifiersNow())) {
			return 0;
		}
		break;
	case kDestroy:
		DestroyWindow(window);
		return 0;
	case WM_DESTROY:
		updateParent(state, window, false);
		return 0;
	default: break;
	}
	return DefWindowProcW(window, message, wParam, lParam);
}

LRESULT CALLBACK viewProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	using Held = std::shared_ptr<ViewState>;
	if (message == WM_NCCREATE) {
		const auto* from = static_cast<const Held*>(reinterpret_cast<const CREATESTRUCTW*>(lParam)->lpCreateParams);
		SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(new Held(*from)));
	}
	auto* const held = reinterpret_cast<Held*>(GetWindowLongPtrW(window, GWLP_USERDATA));
	if (held == nullptr) {
		return DefWindowProcW(window, message, wParam, lParam);
	}
	// A handler can close the window and drop the view, so the state is held here.
	const Held state = *held;
	if (message == WM_NCDESTROY) {
		state->handle->store(nullptr);
		SetWindowLongPtrW(window, GWLP_USERDATA, 0);
		delete held;
		return DefWindowProcW(window, message, wParam, lParam);
	}
	try {
		return handleView(*state, window, message, wParam, lParam);
	} catch (...) {
		return 0;
	}
}

}  // namespace

namespace win {

void viewParentChanged(HWND view) noexcept
{
	SendMessageW(view, parentChangedMessage(), 0, 0);
}

HMENU makeViewMenu(const std::vector<ViewMenuItem>& rows)
{
	const HMENU menu = CreatePopupMenu();
	for (std::size_t i = 0; i < rows.size(); ++i) {
		if (rows[i].title.empty()) {
			AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
			continue;
		}
		// A single ampersand would underline the next letter.
		std::wstring title;
		for (const wchar_t c : wide(rows[i].title)) {
			title.append(c == L'&' ? 2 : 1, c);
		}
		AppendMenuW(menu, MF_STRING | (rows[i].enabled ? MF_ENABLED : MF_GRAYED), i + 1, title.c_str());
	}
	return menu;
}

}  // namespace win

NativeView makeWin32ContentView(const std::shared_ptr<ViewContent>& content, const WindowSize& size)
{
	const HWND parking = win::serviceWindow();
	const LPCWSTR name = win::windowClass(L"Content", &viewProcedure, CS_DBLCLKS);
	if (parking == nullptr || name == nullptr) {
		return nullptr;
	}
	const auto handle = std::make_shared<std::atomic<HWND>>(nullptr);
	auto state = std::make_shared<ViewState>();
	state->handle = handle;
	state->content = content;
	const double scale = win::pixelsPerPoint(parking);
	const HWND window = CreateWindowExW(0, name, L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, static_cast<int>(std::lround(size.width * scale)), static_cast<int>(std::lround(size.height * scale)),
	                                    parking, nullptr, win::thisModule(), &state);
	if (window == nullptr) {
		return nullptr;
	}
	handle->store(window);
	content->invalidate = [handle] {
		if (const HWND view = handle->load()) {
			InvalidateRect(view, nullptr, FALSE);
		}
	};
	updateSize(*state, window);
	return NativeView(window, [handle](void*) {
		const HWND view = handle->load();
		if (view == nullptr) {
			return;
		}
		if (isToolWindowThread()) {
			DestroyWindow(view);
		} else {
			PostMessageW(view, kDestroy, 0, 0);
		}
	});
}

OFXGRIP_NAMESPACE_END
