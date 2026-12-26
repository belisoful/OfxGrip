// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  MediaView.hpp
	@brief A view in the plug-in's window that shows a web page or plays a video.

	Introduced in OfxGrip 0.5.0. This is FxGrip's web view and video view. A `MediaSource` names a
	URL and the sites it may come from. The list also holds every navigation the page attempts, its
	redirects and its frames included. The list does not hold the images, scripts, and streams an
	allowed page loads.

	- An `http` or `https` URL off the list shows a notice in place of the page.
	- A page starts at an `http`, `https`, or `file` URL. A page from the network never opens a file.
	- A video that is a file, or whose URL ends in a movie extension, plays in the system's player.
	  Any other video URL is a hosted player and opens as a page.
	- A hosted player learns which plug-in shows it from the `Referer` header. YouTube refuses to play
	  without one.
	- Cookies and site data live in memory, apart from the host application's own.
	- Nothing loads until the view is in a window, and it stops when the view leaves.

	The routing here holds no platform type. The Mac view compiles into each bundle that
	`ofxgrip_add_plugin` builds.
*/
#pragma once

#include <ofxgrip/core/NativeWindow.hpp>
#include <ofxgrip/core/UrlWhitelist.hpp>

#include <cstdint>
#include <string>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! What a media view shows. Introduced in OfxGrip 0.5.0. */
enum class MediaKind : std::uint8_t {
	Page = 0,
	Video,
};

/*! The content of a media view. Introduced in OfxGrip 0.5.0. */
struct MediaSource {
	MediaKind kind{MediaKind::Page};
	std::string url;
	/*! The sites a page or a video may come from. */
	UrlWhitelist whitelist;
	/*! Starts a video the system's player shows. */
	bool autoplay{false};
	/*! Starts it again at its end. */
	bool loop{false};

	/*! A page from any site. A shipped plug-in sets a narrower list. */
	static MediaSource page(std::string url);
	/*! A video from the common video sites (`UrlWhitelist::defaultVideo`). */
	static MediaSource video(std::string url);
	bool operator==(const MediaSource&) const = default;
};

/*! How a view shows a source. Introduced in OfxGrip 0.5.0. */
enum class MediaRoute : std::uint8_t {
	/*! There is no URL. */
	Nothing = 0,
	/*! The list or the scheme refuses the URL. */
	Blocked,
	/*! In a web view. */
	Page,
	/*! In the system's player. */
	Movie,
};

MediaRoute mediaRouteFor(const MediaSource& source) noexcept;

/*! Whether a page of the source may navigate to a URL. Introduced in OfxGrip 0.5.0. */
bool mediaNavigationAllowed(const MediaSource& source, std::string_view url) noexcept;

/*! The `Referer` a source's first request carries: `https://` and the plug-in's bundle identifier for
    a hosted video. Empty for every other source. Introduced in OfxGrip 0.5.0. */
std::string mediaReferrerFor(const MediaSource& source, std::string_view bundleIdentifier);

/*! A view that shows a source, for `WindowExtension::setContentView`. Null off the main thread and
    where the platform has no media view. Introduced in OfxGrip 0.5.0. */
NativeView makeMediaView(const MediaSource& source, const WindowSize& size);

/*! Changes what a view from `makeMediaView` shows. The source it already shows does not load
    again. False off the main thread and for another view. Introduced in OfxGrip 0.5.0. */
bool setMediaSource(const NativeView& view, const MediaSource& source);

OFXGRIP_NAMESPACE_END
