// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Windows color dialog. It holds 8 bits per channel.
#include "WindowThread.hpp"

#include <ofxgrip/core/ColorPicker.hpp>

#include <commdlg.h>

#include <algorithm>
#include <cmath>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

namespace {

BYTE byteOf(double value) noexcept
{
	return static_cast<BYTE>(std::lround(std::clamp(value, 0.0, 1.0) * 255.0));
}

/*! The dialog has no member for a title. */
UINT_PTR CALLBACK showTitle(HWND dialog, UINT message, WPARAM, LPARAM lParam)
{
	if (message == WM_INITDIALOG) {
		const auto* choice = reinterpret_cast<const CHOOSECOLORW*>(lParam);
		const auto* title = reinterpret_cast<const std::wstring*>(choice->lCustData);
		if (!title->empty()) {
			SetWindowTextW(dialog, title->c_str());
		}
	}
	return 0;
}

}  // namespace

Result<std::optional<RGB>> pickColorInDialog(const std::string& title, const RGB& start)
{
	const HWND owner = win::hostMainWindow();
	if (owner == nullptr) {
		return Error::make(ErrorCode::Unsupported, "This process has no user interface.");
	}
	const std::wstring shown = win::wide(title);
	COLORREF custom[16] = {};
	std::fill_n(custom, 16, RGB(255, 255, 255));
	CHOOSECOLORW choice{};
	choice.lStructSize = sizeof(choice);
	choice.hwndOwner = GetWindowThreadProcessId(owner, nullptr) == GetCurrentThreadId() ? owner : nullptr;
	choice.rgbResult = RGB(byteOf(start.r), byteOf(start.g), byteOf(start.b));
	choice.lpCustColors = custom;
	choice.Flags = CC_RGBINIT | CC_FULLOPEN | CC_ANYCOLOR | CC_ENABLEHOOK;
	choice.lCustData = reinterpret_cast<LPARAM>(&shown);
	choice.lpfnHook = &showTitle;
	if (ChooseColorW(&choice) == FALSE) {
		const DWORD code = CommDlgExtendedError();
		if (code != 0) {
			return Error::make(ErrorCode::HostCall, "The color dialog did not open.").with("code", std::to_string(code));
		}
		return std::optional<ofxgrip::RGB>();
	}
	return std::optional<ofxgrip::RGB>(ofxgrip::RGB{GetRValue(choice.rgbResult) / 255.0, GetGValue(choice.rgbResult) / 255.0, GetBValue(choice.rgbResult) / 255.0});
}

OFXGRIP_NAMESPACE_END
