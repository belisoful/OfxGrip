// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ProjectScale.hpp
	@brief The full project size an instance keeps where a host shrinks the project (Q-RESOLVE-041).

	Introduced in OfxGrip 0.5.0.
*/
#pragma once

#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <mutex>
#include <optional>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! The timeline size a companion stated for this process.
    @discussion A statement adds a file to the channel's `Timeline` folder, so the folder's
    modification time keys the cache: each call costs one `stat`, and the folder is listed again
    only after it changes. One cache serves every instance in the binary. */
std::optional<Point2D> statedTimelineSize(PathService& paths);

/*! The reference project size of one instance: the largest size of the current shape it has seen,
    or the size a companion stated. Safe on concurrent render threads. */
class ProjectScale {
public:
	/*! The blob of the instance state that holds the reference: two 64-bit floats, width and
	    height. */
	static constexpr std::string_view kStateKey = "ofxgrip.projectReference";

	/*! The factor from the host's canonical coordinates to the full project's, 1 or more.
	    `changed` receives the blob to store when the call moved the reference. */
	double factor(Point2D hostProjectSize, std::optional<Point2D> stated, std::optional<Bytes>& changed);
	/*! Takes the reference from its blob. */
	void restore(const Bytes& data);
	/*! Forgets the reference. */
	void reset();

private:
	std::mutex mutex_;
	Point2D reference_{};
};

OFXGRIP_NAMESPACE_END
