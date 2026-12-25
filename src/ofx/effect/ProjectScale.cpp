// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/ProjectScale.hpp>

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/InstanceChannel.hpp>

#include <cmath>
#include <filesystem>

OFXGRIP_NAMESPACE_BEGIN

namespace {

bool sameShape(Point2D a, Point2D b)
{
	return a.x > 0.0 && a.y > 0.0 && b.x > 0.0 && b.y > 0.0 && std::abs(a.x / a.y - b.x / b.y) < 1e-3 * (b.x / b.y);
}

}  // namespace

std::optional<Point2D> statedTimelineSize(PathService& paths)
{
	static std::mutex mutex;
	static std::filesystem::path directory;
	static std::filesystem::file_time_type stamp;
	static bool read = false;
	static std::optional<Point2D> size;
	std::lock_guard<std::mutex> lock(mutex);
	if (directory.empty()) {
		directory = paths.channelDirectory();
	}
	ChannelMailbox mailbox(directory);
	std::error_code ec;
	const std::filesystem::file_time_type now = std::filesystem::last_write_time(mailbox.timelineDirectory(), ec);
	if (ec) {
		size.reset();
		read = false;
		return size;
	}
	if (!read || now != stamp) {
		size.reset();
		if (const std::optional<ChannelTimelineSize> stated = mailbox.timelineSize(currentProcessId())) {
			size = Point2D{static_cast<double>(stated->width), static_cast<double>(stated->height)};
		}
		// The read may remove older statements, which changes the folder again.
		stamp = std::filesystem::last_write_time(mailbox.timelineDirectory(), ec);
		read = !ec;
	}
	return size;
}

double ProjectScale::factor(Point2D size, std::optional<Point2D> stated, std::optional<Bytes>& changed)
{
	changed.reset();
	if (size.x <= 0.0 || size.y <= 0.0) {
		return 1.0;
	}
	std::lock_guard<std::mutex> lock(mutex_);
	Point2D reference = reference_;
	if (stated && sameShape(*stated, size) && size.x <= stated->x) {
		reference = *stated;
	} else if (!sameShape(reference_, size) || size.x > reference_.x) {
		reference = size;
	}
	if (reference.x != reference_.x || reference.y != reference_.y) {
		reference_ = reference;
		Bytes data;
		ByteWriter w(data);
		w.f64(reference.x);
		w.f64(reference.y);
		changed = std::move(data);
	}
	return reference.x / size.x;
}

void ProjectScale::restore(const Bytes& data)
{
	ByteReader r(data);
	Point2D size;
	if (r.f64(size.x) && r.f64(size.y) && size.x > 0.0 && size.y > 0.0) {
		std::lock_guard<std::mutex> lock(mutex_);
		reference_ = size;
	}
}

void ProjectScale::reset()
{
	std::lock_guard<std::mutex> lock(mutex_);
	reference_ = Point2D{};
}

OFXGRIP_NAMESPACE_END
