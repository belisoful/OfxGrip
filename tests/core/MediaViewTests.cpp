// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// What a media view shows for a source, on every platform.
#include <ofxgrip/core/MediaView.hpp>

#include <gtest/gtest.h>

using namespace ofxgrip;

namespace {

MediaSource only(MediaKind kind, const char* url, const char* site)
{
	MediaSource source;
	source.kind = kind;
	source.url = url;
	source.whitelist = {site};
	return source;
}

}  // namespace

TEST(MediaRoute, APageOpensFromAnAllowedSite)
{
	EXPECT_EQ(mediaRouteFor(MediaSource::page("")), MediaRoute::Nothing);
	EXPECT_EQ(mediaRouteFor(MediaSource::page("https://example.com/help")), MediaRoute::Page);
	EXPECT_EQ(mediaRouteFor(MediaSource::page("file:///tmp/help/index.html")), MediaRoute::Page);
	EXPECT_EQ(mediaRouteFor(only(MediaKind::Page, "HTTPS://www.example.com/", "example.com")), MediaRoute::Page);
	EXPECT_EQ(mediaRouteFor(only(MediaKind::Page, "https://evilexample.com/", "example.com")), MediaRoute::Blocked);
	EXPECT_EQ(mediaRouteFor(MediaSource{MediaKind::Page, "https://example.com/", {}, false, false}), MediaRoute::Blocked);
	// A movie is a page's to show when the plug-in asks for a page.
	EXPECT_EQ(mediaRouteFor(MediaSource::page("https://example.com/a.mp4")), MediaRoute::Page);
}

TEST(MediaRoute, OnlyWebAndFileUrlsOpen)
{
	for (const char* url : {"javascript:alert(1)", "data:text/html,x", "about:blank", "ftp://example.com/", "example.com", "http", ":", "smb://server/share"}) {
		EXPECT_EQ(mediaRouteFor(MediaSource::page(url)), MediaRoute::Blocked) << url;
		EXPECT_EQ(mediaRouteFor(MediaSource::video(url)), MediaRoute::Blocked) << url;
	}
}

TEST(MediaRoute, ABackslashCannotHideTheHost)
{
	EXPECT_EQ(mediaRouteFor(only(MediaKind::Page, "https://evil.com\\@example.com/", "example.com")), MediaRoute::Blocked);
}

TEST(MediaRoute, AVideoPlaysInThePlayerOrOnItsSite)
{
	EXPECT_EQ(mediaRouteFor(MediaSource::video("https://www.youtube.com/embed/abc")), MediaRoute::Page);
	EXPECT_EQ(mediaRouteFor(MediaSource::video("https://example.com/a.mp4")), MediaRoute::Blocked);
	EXPECT_EQ(mediaRouteFor(only(MediaKind::Video, "https://example.com/a.MP4?t=1#x", "example.com")), MediaRoute::Movie);
	EXPECT_EQ(mediaRouteFor(only(MediaKind::Video, "https://example.com/live.m3u8", "example.com")), MediaRoute::Movie);
	EXPECT_EQ(mediaRouteFor(only(MediaKind::Video, "https://example.com/watch?file=a.mp4", "example.com")), MediaRoute::Page);
	EXPECT_EQ(mediaRouteFor(only(MediaKind::Video, "https://example.com/a.webm", "example.com")), MediaRoute::Page);
	// A file needs no entry in a list of sites.
	EXPECT_EQ(mediaRouteFor(MediaSource::video("file:///tmp/clip.mxf")), MediaRoute::Movie);
	EXPECT_EQ(mediaRouteFor(MediaSource::video("file:///tmp/clip.webm")), MediaRoute::Page);
}

TEST(MediaRoute, OnlyAHostedVideoNamesThePlugIn)
{
	EXPECT_EQ(mediaReferrerFor(MediaSource::video("https://www.youtube.com/embed/x"), "com.Example.Glow"), "https://com.example.glow");
	EXPECT_EQ(mediaReferrerFor(MediaSource::video("https://www.youtube.com/embed/x"), ""), "");
	EXPECT_EQ(mediaReferrerFor(MediaSource::video("https://example.com/x"), "com.example.glow"), "");
	EXPECT_EQ(mediaReferrerFor(MediaSource::video("https://youtube.com/x.mp4"), "com.example.glow"), "");
	EXPECT_EQ(mediaReferrerFor(MediaSource::page("https://www.youtube.com/embed/x"), "com.example.glow"), "");
}

TEST(MediaRoute, NavigationStaysOnTheList)
{
	const MediaSource source = only(MediaKind::Page, "https://example.com/", "example.com");
	EXPECT_TRUE(mediaNavigationAllowed(source, "https://help.example.com/a"));
	EXPECT_FALSE(mediaNavigationAllowed(source, "https://other.com/?example.com"));
	EXPECT_FALSE(mediaNavigationAllowed(source, "mailto:a@example.com"));
	EXPECT_FALSE(mediaNavigationAllowed(source, ""));
	EXPECT_TRUE(mediaNavigationAllowed(source, "about:srcdoc"));
	EXPECT_TRUE(mediaNavigationAllowed(source, "blob:https://example.com/1"));
}

TEST(MediaRoute, OnlyAPageFromAFileOpensFiles)
{
	EXPECT_FALSE(mediaNavigationAllowed(MediaSource::page("https://example.com/"), "file:///etc/passwd"));
	EXPECT_TRUE(mediaNavigationAllowed(MediaSource::page("file:///tmp/help/index.html"), "file:///tmp/help/two.html"));
	EXPECT_TRUE(mediaNavigationAllowed(MediaSource::video("file:///tmp/clip.webm"), "file:///tmp/clip.webm"));
}

TEST(MediaRoute, AnotherViewTakesNoSource)
{
	EXPECT_FALSE(setMediaSource(nullptr, MediaSource::page("https://example.com/")));
}
