// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ColorPicker.hpp>

#include <ofxgrip/core/NativeWindow.hpp>

#include <atomic>
#include <mutex>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

#if defined(__APPLE__)
// Defined by the Mac platform module (src/mac/ColorPanel.mm).
Result<std::optional<RGB>> pickColorInPanel(const std::string& title, const RGB& start);
#elif defined(_WIN32)
// Defined by the Windows platform sources (src/win/ColorDialog.cpp).
Result<std::optional<RGB>> pickColorInDialog(const std::string& title, const RGB& start);
#endif

namespace {

std::mutex gMutex;
ColorPicker gReplacement;
std::atomic<bool> gOpen{false};

/*! Marks the dialog as open. */
class Opened {
public:
	Opened() : first_(!gOpen.exchange(true)) {}
	~Opened()
	{
		if (first_) {
			gOpen = false;
		}
	}
	Opened(const Opened&) = delete;
	Opened& operator=(const Opened&) = delete;
	explicit operator bool() const noexcept { return first_; }

private:
	bool first_;
};

}  // namespace

Result<std::optional<RGB>> pickColor(const std::string& title, const RGB& start)
{
	if (!isWindowThread()) {
		return Error::make(ErrorCode::WrongPhase, "A color dialog opens on the thread windows belong to.");
	}
	// The host keeps calling the plug-in while the dialog waits.
	const Opened opened;
	if (!opened) {
		return Error::make(ErrorCode::WrongPhase, "A color dialog is open already.");
	}
	ColorPicker replacement;
	{
		const std::lock_guard lock(gMutex);
		replacement = gReplacement;
	}
	if (replacement) {
		return replacement(title, start);
	}
#if defined(__APPLE__)
	return pickColorInPanel(title, start);
#elif defined(_WIN32)
	return pickColorInDialog(title, start);
#else
	return Error::make(ErrorCode::Unsupported, "This system has no color dialog for a plug-in.");
#endif
}

void setColorPicker(ColorPicker replacement)
{
	const std::lock_guard lock(gMutex);
	gReplacement.swap(replacement);
}

OFXGRIP_NAMESPACE_END
