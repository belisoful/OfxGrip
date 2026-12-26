// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/MediaView.hpp>

#if defined(__APPLE__)
#include <ofxgrip/core/MacClassNames.hpp>
#endif

#include <algorithm>
#include <array>
#include <iterator>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

#if defined(__APPLE__)
// Defined by the Mac platform module (src/mac/PanelWindow.mm).
NativeView makeAppKitMediaView(const std::string& className, const MediaSource& source, const WindowSize& size);
bool setAppKitMediaSource(void* view, const MediaSource& source);
#endif

namespace {

char lower(char c) noexcept
{
	return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool equalIgnoringCase(std::string_view a, std::string_view b) noexcept
{
	return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) { return lower(x) == lower(y); });
}

bool hasScheme(std::string_view url, std::string_view scheme) noexcept
{
	return url.size() > scheme.size() && url[scheme.size()] == ':' && equalIgnoringCase(url.substr(0, scheme.size()), scheme);
}

bool isRemote(std::string_view url) noexcept
{
	return hasScheme(url, "http") || hasScheme(url, "https");
}

/*! The extension of the URL's last path segment, without the dot. */
std::string_view extensionOf(std::string_view url) noexcept
{
	url = url.substr(0, url.find_first_of("?#"));
	const std::size_t slash = url.rfind('/');
	const std::string_view name = slash == std::string_view::npos ? url : url.substr(slash + 1);
	const std::size_t dot = name.rfind('.');
	return dot == std::string_view::npos ? std::string_view{} : name.substr(dot + 1);
}

/*! The formats the system's player opens from a URL. It does not play WebM, and a web view does. */
bool isMovie(std::string_view url) noexcept
{
	constexpr std::array<std::string_view, 4> extensions{"mp4", "m4v", "mov", "m3u8"};
	const std::string_view extension = extensionOf(url);
	return std::any_of(extensions.begin(), extensions.end(), [&](std::string_view e) { return equalIgnoringCase(e, extension); });
}

}  // namespace

MediaSource MediaSource::page(std::string url)
{
	return {MediaKind::Page, std::move(url), UrlWhitelist::allowAll(), false, false};
}

MediaSource MediaSource::video(std::string url)
{
	return {MediaKind::Video, std::move(url), UrlWhitelist::defaultVideo(), false, false};
}

MediaRoute mediaRouteFor(const MediaSource& source) noexcept
{
	const std::string_view url = source.url;
	if (url.empty()) {
		return MediaRoute::Nothing;
	}
	const bool file = hasScheme(url, "file");
	// A web view reads a backslash as a slash, so the host it opens is not the host the list sees.
	if ((!file && !isRemote(url)) || url.find('\\') != std::string_view::npos) {
		return MediaRoute::Blocked;
	}
	// A video file is the plug-in's own choice, and the list names sites.
	if (!(file && source.kind == MediaKind::Video) && !source.whitelist.matches(url)) {
		return MediaRoute::Blocked;
	}
	if (source.kind == MediaKind::Video && (isMovie(url) || (file && !equalIgnoringCase(extensionOf(url), "webm")))) {
		return MediaRoute::Movie;
	}
	return MediaRoute::Page;
}

bool mediaNavigationAllowed(const MediaSource& source, std::string_view url) noexcept
{
	if (isRemote(url)) {
		return source.whitelist.matches(url);
	}
	if (hasScheme(url, "file")) {
		return hasScheme(source.url, "file") && (source.kind == MediaKind::Video || source.whitelist.matches(url));
	}
	// An allowed page writes the content of these itself.
	return hasScheme(url, "about") || hasScheme(url, "blob") || hasScheme(url, "data");
}

std::string mediaReferrerFor(const MediaSource& source, std::string_view bundleIdentifier)
{
	if (source.kind != MediaKind::Video || bundleIdentifier.empty() || !isRemote(source.url) || mediaRouteFor(source) != MediaRoute::Page) {
		return {};
	}
	std::string referrer = "https://";
	std::transform(bundleIdentifier.begin(), bundleIdentifier.end(), std::back_inserter(referrer), lower);
	return referrer;
}

NativeView makeMediaView(const MediaSource& source, const WindowSize& size)
{
	if (!isWindowThread()) {
		return nullptr;
	}
#if defined(__APPLE__)
	return makeAppKitMediaView(macClassName("OGMediaView"), source, size);
#else
	(void)source;
	(void)size;
	return nullptr;
#endif
}

bool setMediaSource(const NativeView& view, const MediaSource& source)
{
	if (view == nullptr || !isWindowThread()) {
		return false;
	}
#if defined(__APPLE__)
	return setAppKitMediaSource(view.get(), source);
#else
	(void)source;
	return false;
#endif
}

OFXGRIP_NAMESPACE_END
