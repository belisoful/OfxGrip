// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/InstanceWindow.hpp>

#include <utility>

OFXGRIP_NAMESPACE_BEGIN

Error InstanceWindow::present(const WindowSize& size)
{
	return open(WindowRequest{title, size, std::nullopt});
}

Error InstanceWindow::present(const WindowSize& minimum, const WindowSize& maximum)
{
	return open(WindowRequest{title, minimum, maximum});
}

Error InstanceWindow::open(WindowRequest request)
{
	if (!isWindowThread()) {
		return Error::make(ErrorCode::WrongPhase, "The window opens only on the host's main thread");
	}
	if (window_ == nullptr) {
		if (request.title.empty()) {
			request.title = effectName();
		}
		window_ = makeNativeWindow(request, [this] {
			window_.reset();
			// The handler may replace itself or present again.
			if (const std::function<void()> handler = onClosed) {
				handler();
			}
		});
		if (window_ == nullptr) {
			return Error::make(ErrorCode::Unsupported, "This host cannot show the plug-in's window");
		}
		window_->setContent(content_);
	} else if (request.size != size_ || request.maximumSize != maximumSize_) {
		const auto usable = [](const WindowSize& size) { return size.width > 0 && size.height > 0; };
		if (!usable(request.size) || !usable(request.maximumSize.value_or(request.size))) {
			return Error::make(ErrorCode::Unsupported, "A window cannot have an empty size");
		}
		window_->resize(request.size, request.maximumSize);
	}
	size_ = request.size;
	maximumSize_ = request.maximumSize;
	window_->show();
	return Error::none();
}

bool InstanceWindow::close()
{
	const std::unique_ptr<NativeWindow> closing = std::move(window_);
	return closing != nullptr;
}

void InstanceWindow::setContentView(NativeView view)
{
	if (view == content_) {
		return;
	}
	content_ = std::move(view);
	if (window_ != nullptr) {
		window_->setContent(content_);
	}
}

OFXGRIP_NAMESPACE_END
