// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  MediaFile.hpp
	@brief Small pictures from an image file or a movie file, for a view.

	Introduced in OfxGrip 0.5.0. The system reads the files:

	- macOS: ImageIO, and AVFoundation, which loads at the first movie.
	- Windows: the Imaging Component, and Media Foundation, which loads at the first movie. An edition of
	  Windows without the media features reads no movie.
	- Linux: nothing reads an image or a movie, and every function returns nothing.

	A picture is 8-bit premultiplied sRGB RGBA with the bottom row first, as `DrawKit::image` takes it.
	Every function may run on any thread, and reading takes time, so a view reads on a thread of its own.
*/
#pragma once

#include <ofxgrip/core/Image.hpp>

#include <filesystem>
#include <memory>
#include <optional>

OFXGRIP_NAMESPACE_BEGIN

/*! An image file's first image, upright, with its longest side at most `longestSide` pixels. A smaller
    image keeps its size. Nothing when the file is no image the system reads. Introduced in
    OfxGrip 0.5.0. */
std::optional<ImageBuffer> readImageFile(const std::filesystem::path& file, int longestSide);

/*! An open movie file. One thread opens it, reads it, and destroys it. Introduced in OfxGrip 0.5.0. */
class MovieReader {
public:
	virtual ~MovieReader() = default;
	MovieReader(const MovieReader&) = delete;
	MovieReader& operator=(const MovieReader&) = delete;

	/*! The length in seconds, or 0 when it is unknown. */
	virtual double duration() const noexcept = 0;
	/*! The picture shown at a time in seconds. Nothing when the file ends before it or breaks off. Times
	    that go up read fastest. */
	virtual std::optional<ImageBuffer> pictureAt(double seconds) = 0;

protected:
	MovieReader() = default;
};

/*! Opens a movie file for pictures with a longest side of at most `longestSide` pixels. Null when the file
    is no movie the system reads. Introduced in OfxGrip 0.5.0. */
std::unique_ptr<MovieReader> openMovieFile(const std::filesystem::path& file, int longestSide);

OFXGRIP_NAMESPACE_END
