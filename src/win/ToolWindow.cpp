// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Windows window: a tool window the host's main window owns, so it stays above it.
#include "ContentView.hpp"
#include "ViewDrawKit.hpp"
#include "WindowThread.hpp"

#include <ofxgrip/core/NativeWindow.hpp>

#include <dwmapi.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr UINT kDestroy = WM_APP + 1;
/*! `DWMWA_USE_IMMERSIVE_DARK_MODE`, which older SDK headers do not declare. */
constexpr DWORD kDarkCaption = 20;

SIZE pixels(const WindowSize& size, double scale) noexcept
{
	return {std::lround(size.width * scale), std::lround(size.height * scale)};
}

/*! What the window procedure shares with the NativeWindow. Window thread only, but for `window` and
    `detached`. */
struct ToolState {
	std::atomic<HWND> window{nullptr};
	std::atomic<bool> detached{false};
	std::function<void()> closed;
	WindowSize minimum;
	std::optional<WindowSize> maximum;
	NativeView content;

	HWND view() const noexcept { return static_cast<HWND>(content.get()); }

	/*! A maximum below the minimum rises to it. */
	void setLimits(const WindowSize& least, const std::optional<WindowSize>& most) noexcept
	{
		minimum = least;
		maximum.reset();
		if (most) {
			maximum = WindowSize{std::max(most->width, least.width), std::max(most->height, least.height)};
		}
	}

	/*! The outer size of the window for a content size. */
	SIZE outer(HWND at, const WindowSize& size) const noexcept
	{
		const SIZE inner = pixels(size, win::pixelsPerPoint(at));
		RECT r{0, 0, inner.cx, inner.cy};
		AdjustWindowRectExForDpi(&r, static_cast<DWORD>(GetWindowLongPtrW(at, GWL_STYLE)), FALSE, static_cast<DWORD>(GetWindowLongPtrW(at, GWL_EXSTYLE)), GetDpiForWindow(at));
		return {r.right - r.left, r.bottom - r.top};
	}

	void layout(HWND at) const noexcept
	{
		if (const HWND child = view(); child != nullptr && GetAncestor(child, GA_PARENT) == at) {
			RECT r{};
			GetClientRect(at, &r);
			SetWindowPos(child, nullptr, 0, 0, r.right, r.bottom, SWP_NOZORDER | SWP_NOACTIVATE);
		}
	}

	/*! Takes the view out of the window, so it outlives it. */
	void removeContent(HWND at) noexcept
	{
		const NativeView leaving = std::exchange(content, nullptr);
		const auto child = static_cast<HWND>(leaving.get());
		if (child == nullptr || GetAncestor(child, GA_PARENT) != at) {
			return;
		}
		const HWND parking = win::serviceWindow();
		if (parking == nullptr) {
			return;
		}
		ShowWindow(child, SW_HIDE);
		SetParent(child, parking);
		win::viewParentChanged(child);
	}
};

void applyAppearance(HWND window) noexcept
{
	const BOOL dark = win::prefersDark() ? TRUE : FALSE;
	DwmSetWindowAttribute(window, kDarkCaption, &dark, sizeof dark);
}

LRESULT handleTool(ToolState& state, HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message) {
	case WM_SIZE:
		state.layout(window);
		return 0;
	case WM_GETMINMAXINFO:
		if (state.maximum) {
			auto& limits = *reinterpret_cast<MINMAXINFO*>(lParam);
			const SIZE least = state.outer(window, state.minimum);
			const SIZE most = state.outer(window, *state.maximum);
			limits.ptMinTrackSize = {least.cx, least.cy};
			limits.ptMaxTrackSize = {most.cx, most.cy};
		}
		return 0;
	case WM_DPICHANGED: {
		const RECT& to = *reinterpret_cast<const RECT*>(lParam);
		SetWindowPos(window, nullptr, to.left, to.top, to.right - to.left, to.bottom - to.top, SWP_NOZORDER | SWP_NOACTIVATE);
		return 0;
	}
	case WM_ERASEBKGND: {
		RECT r{};
		GetClientRect(window, &r);
		win::fillBackground(reinterpret_cast<HDC>(wParam), r);
		return 1;
	}
	case WM_SETTINGCHANGE:
	case WM_THEMECHANGED:
		applyAppearance(window);
		RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
		break;
	case WM_SETFOCUS:
		// The Delete key meant for a selected point goes to the view after any click on the window.
		if (const HWND child = state.view(); child != nullptr) {
			SetFocus(child);
			return 0;
		}
		break;
	case WM_CLOSE:
	case kDestroy:
		DestroyWindow(window);
		return 0;
	case WM_DESTROY: {
		// The user closed the window, its NativeWindow is gone (`detached`), or the host destroyed
		// its main window and with it every window that one owns.
		state.window = nullptr;
		state.removeContent(window);
		const std::function<void()> handler = std::exchange(state.closed, nullptr);
		if (handler && !state.detached) {
			handler();
		}
		return 0;
	}
	default: break;
	}
	return DefWindowProcW(window, message, wParam, lParam);
}

LRESULT CALLBACK toolProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	using Held = std::shared_ptr<ToolState>;
	if (message == WM_NCCREATE) {
		const auto* from = static_cast<const Held*>(reinterpret_cast<const CREATESTRUCTW*>(lParam)->lpCreateParams);
		SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(new Held(*from)));
	}
	auto* const held = reinterpret_cast<Held*>(GetWindowLongPtrW(window, GWLP_USERDATA));
	if (held == nullptr) {
		return DefWindowProcW(window, message, wParam, lParam);
	}
	// A handler may destroy the window and the NativeWindow, so the state is held here.
	const Held state = *held;
	if (message == WM_NCDESTROY) {
		state->window = nullptr;
		SetWindowLongPtrW(window, GWLP_USERDATA, 0);
		delete held;
		return DefWindowProcW(window, message, wParam, lParam);
	}
	try {
		return handleTool(*state, window, message, wParam, lParam);
	} catch (...) {
		return 0;
	}
}

class ToolWindow final : public NativeWindow {
public:
	explicit ToolWindow(std::shared_ptr<ToolState> state) : state_(std::move(state)) {}

	~ToolWindow() override
	{
		state_->detached = true;
		const HWND window = state_->window;
		if (window == nullptr) {
			return;
		}
		if (isToolWindowThread()) {
			DestroyWindow(window);
		} else {
			PostMessageW(window, kDestroy, 0, 0);
		}
	}

	void show() override
	{
		const HWND window = state_->window;
		if (window == nullptr) {
			return;
		}
		if (!IsWindowVisible(window)) {
			center(window);
		}
		// The host keeps the keyboard until the user clicks the window.
		ShowWindow(window, SW_SHOWNOACTIVATE);
		SetWindowPos(window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	}

	void resize(const WindowSize& size, const std::optional<WindowSize>& maximumSize) override
	{
		const HWND window = state_->window;
		if (window == nullptr) {
			return;
		}
		state_->setLimits(size, maximumSize);
		RECT now{};
		GetClientRect(window, &now);
		const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
		SetWindowLongPtrW(window, GWL_STYLE, maximumSize ? style | WS_THICKFRAME : style & ~static_cast<LONG_PTR>(WS_THICKFRAME));
		WindowSize inner = size;
		if (state_->maximum) {
			const double scale = win::pixelsPerPoint(window);
			inner.width = std::clamp(now.right / scale, size.width, state_->maximum->width);
			inner.height = std::clamp(now.bottom / scale, size.height, state_->maximum->height);
		}
		const SIZE outer = state_->outer(window, inner);
		SetWindowPos(window, nullptr, 0, 0, outer.cx, outer.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
	}

	void* parentView() const noexcept override { return state_->window; }

	void setContent(NativeView view) override
	{
		const HWND window = state_->window;
		if (window == nullptr) {
			return;
		}
		if (view == state_->content) {
			return;
		}
		state_->removeContent(window);
		const auto child = static_cast<HWND>(view.get());
		if (!IsWindow(child) || SetParent(child, window) == nullptr) {
			return;
		}
		state_->content = std::move(view);
		state_->layout(window);
		ShowWindow(child, SW_SHOWNA);
		win::viewParentChanged(child);
	}

private:
	/*! Over the host's main window, and on its screen. */
	static void center(HWND window) noexcept
	{
		const HWND host = GetWindow(window, GW_OWNER);
		RECT own{};
		RECT over{};
		if (!GetWindowRect(window, &own) || !GetWindowRect(host, &over)) {
			return;
		}
		const LONG width = own.right - own.left;
		const LONG height = own.bottom - own.top;
		LONG x = (over.left + over.right - width) / 2;
		LONG y = (over.top + over.bottom - height) / 2;
		MONITORINFO screen{};
		screen.cbSize = sizeof screen;
		if (const HMONITOR monitor = MonitorFromWindow(host, MONITOR_DEFAULTTONULL); monitor != nullptr && GetMonitorInfoW(monitor, &screen)) {
			x = std::max(screen.rcWork.left, std::min(x, screen.rcWork.right - width));
			y = std::max(screen.rcWork.top, std::min(y, screen.rcWork.bottom - height));
		}
		SetWindowPos(window, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
	}

	std::shared_ptr<ToolState> state_;
};

}  // namespace

std::unique_ptr<NativeWindow> makeToolWindow(const WindowRequest& request, std::function<void()> closed)
{
	const HWND host = win::hostMainWindow();
	if (host == nullptr || win::serviceWindow() == nullptr) {
		return nullptr;
	}
	const LPCWSTR name = win::windowClass(L"Tool", &toolProcedure, 0);
	if (name == nullptr) {
		return nullptr;
	}
	auto state = std::make_shared<ToolState>();
	state->closed = std::move(closed);
	state->setLimits(request.size, request.maximumSize);
	DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
	if (request.maximumSize) {
		style |= WS_THICKFRAME;
	}
	RECT over{};
	GetWindowRect(host, &over);
	// Made at the host's place, so it takes the scale of the host's screen.
	const HWND window = CreateWindowExW(WS_EX_TOOLWINDOW, name, win::wide(request.title).c_str(), style, over.left, over.top, 0, 0, host, nullptr, win::thisModule(), &state);
	if (window == nullptr) {
		return nullptr;
	}
	state->window = window;
	applyAppearance(window);
	const SIZE size = state->outer(window, request.size);
	SetWindowPos(window, nullptr, 0, 0, size.cx, size.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	return std::make_unique<ToolWindow>(std::move(state));
}

OFXGRIP_NAMESPACE_END
