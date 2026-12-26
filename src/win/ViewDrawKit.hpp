// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ViewDrawKit.hpp
	@brief Draws a ViewContent into a Windows device context through Direct2D and DirectWrite.

	Introduced in OfxGrip 0.5.0. The Direct2D target is the software one, so a view opens no GPU
	driver inside the host.
*/
#pragma once

#include "WindowThread.hpp"

#include <ofxgrip/core/ViewContent.hpp>

#include <memory>

OFXGRIP_NAMESPACE_BEGIN

namespace win {

/*! Whether the user's apps are dark. */
bool prefersDark() noexcept;

/*! A standard color in the user's light, dark, or high-contrast appearance. */
OverlayColor systemColor(OverlayColorRole role) noexcept;

/*! Fills an area with the background color. */
void fillBackground(HDC context, const RECT& area) noexcept;

/*! Draws one view. It keeps its Direct2D target between draws. */
class ViewPainter {
public:
	ViewPainter();
	~ViewPainter();
	ViewPainter(const ViewPainter&) = delete;
	ViewPainter& operator=(const ViewPainter&) = delete;

	/*! Fills the area with the background color and draws the content over it. */
	void paint(HDC context, const RECT& area, double pixelsPerPoint, ViewContent& content);

private:
	struct Target;
	std::unique_ptr<Target> target_;
};

}  // namespace win

OFXGRIP_NAMESPACE_END
