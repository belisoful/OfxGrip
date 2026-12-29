// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/features/StoredFrames.hpp>

#include <ofxgrip/adapters/aegrip/SystemServices.hpp>
#include <ofxgrip/core/Uuid.hpp>

#include <algorithm>
#include <optional>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

std::shared_ptr<const FrameData> StoredFrames::in(const InstanceState& state) const
{
	const Bytes* bytes = state.find(key_);
	return bytes == nullptr ? nullptr : read(*bytes);
}

std::shared_ptr<const FrameData> StoredFrames::read(std::span<const std::uint8_t> bytes) const
{
	{
		const std::lock_guard lock(mutex_);
		const auto found = std::find_if(decoded_.begin(), decoded_.end(), [&](const auto& each) { return std::equal(bytes.begin(), bytes.end(), each.first.begin(), each.first.end()); });
		if (found != decoded_.end()) {
			return found->second;
		}
	}
	auto data = std::make_shared<FrameData>();
	if (Error error = FrameData::decode(bytes, make().spillDirectory(), *data)) {
		systemLog().warning("The frames stored under " + key_ + " do not read: " + error.describe());
		return nullptr;
	}
	const std::lock_guard lock(mutex_);
	decoded_.emplace_front(Bytes(bytes.begin(), bytes.end()), data);
	if (decoded_.size() > kMostDecoded) {
		decoded_.pop_back();
	}
	return data;
}

FrameData StoredFrames::make() const
{
	FrameData data;
	const std::filesystem::path cache = paths_ == nullptr ? std::filesystem::path() : paths_->cacheDirectory();
	if (cache.is_absolute()) {
		data.setSpillDirectory(cache / folder_);
	}
	data.instanceUuid = ofxgrip::makeUuid();
	return data;
}

void StoredFrames::removeOlderThan(std::chrono::hours age) const
{
	namespace fs = std::filesystem;
	const fs::path folder = make().spillDirectory();
	const std::string extension = FrameData().spillFileFor(0).extension().string();
	const auto oldest = fs::file_time_type::clock::now() - age;
	std::error_code error;
	for (fs::directory_iterator each(folder, error), end; !error && each != end; each.increment(error)) {
		std::error_code unread;
		const auto written = fs::last_write_time(each->path(), unread);
		if (!unread && written < oldest && each->path().extension() == extension) {
			fs::remove(each->path(), unread);
		}
	}
}

FrameData StoredFrames::copy(const FrameData& from) const
{
	FrameData data = make();
	data.frameDuration = from.frameDuration;
	data.header = from.header;
	data.setSpillThreshold(from.spillThreshold());
	for (const long frame : from.frames()) {
		if (std::optional<Bytes> record = from.at(frame)) {
			data.set(frame, std::move(*record));
		}
	}
	return data;
}

OFXGRIP_AEGRIP_NAMESPACE_END
