// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/FrameData.hpp>

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/Number.hpp>
#include <ofxgrip/core/SharedFile.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {
// Stream layout (little-endian):
//   magic "OGFD", u16 codec version, u16 reserved
//   f64 frame duration, str instance uuid, u32 spill threshold (0xFFFFFFFF never),
//   u16 header count (version 2: u32), [str key, value]...
//   u32 record count, [i32 frame (version 2: i64 as two u32, the low one first), u8 spilled, (spilled ? u32 length : bytes data)]...
constexpr std::string_view kMagic = "OGFD";
constexpr std::size_t kLongestIdentifier = 64;

/*! Whether an identifier can be part of a file name. A stored one comes from a document. */
bool isIdentifier(std::string_view text) noexcept
{
	return text.size() <= kLongestIdentifier && std::all_of(text.begin(), text.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; });
}
}  // namespace

void FrameData::set(long frame, Bytes record)
{
	Record& r = records_[frame];
	r.data = std::move(record);
	r.spilled = false;
	r.loaded = true;
	r.length = r.data.size();
	dirty_ = true;
}

bool FrameData::has(long frame) const noexcept
{
	return records_.count(frame) != 0;
}

bool FrameData::loadSpilled(long frame, Record& record) const
{
	const std::filesystem::path file = spillFileFor(frame);
	std::string text;
	// A file of another length is cut short, or is not the record.
	if (file.empty() || !readSharedFile(file, text) || text.size() != record.length) {
		return false;
	}
	record.data.assign(text.begin(), text.end());
	record.loaded = true;
	return true;
}

std::optional<Bytes> FrameData::at(long frame) const
{
	auto it = records_.find(frame);
	if (it == records_.end()) {
		return std::nullopt;
	}
	if (it->second.loaded) {
		return it->second.data;
	}
	Record copy = it->second;
	if (!loadSpilled(frame, copy)) {
		return std::nullopt;
	}
	return copy.data;
}

std::optional<Bytes> FrameData::latestAtOrBefore(long frame, long* foundFrame) const
{
	auto it = records_.upper_bound(frame);
	while (it != records_.begin()) {
		--it;
		std::optional<Bytes> data = at(it->first);
		if (data) {
			if (foundFrame != nullptr) {
				*foundFrame = it->first;
			}
			return data;
		}
	}
	return std::nullopt;
}

void FrameData::remove(long frame)
{
	auto it = records_.find(frame);
	if (it == records_.end()) {
		return;
	}
	if (it->second.spilled) {
		std::error_code ec;
		std::filesystem::remove(spillFileFor(frame), ec);
	}
	records_.erase(it);
	dirty_ = true;
}

void FrameData::clear()
{
	if (records_.empty()) {
		return;
	}
	removeSpillFiles();
	records_.clear();
	dirty_ = true;
}

std::vector<long> FrameData::frames() const
{
	std::vector<long> out;
	out.reserve(records_.size());
	for (const auto& [frame, record] : records_) {
		out.push_back(frame);
	}
	return out;
}

long FrameData::frameIndexFor(double timeInSeconds) const noexcept
{
	if (!(frameDuration > 0.0)) {
		return integerFrom<long>(std::floor(timeInSeconds));
	}
	return integerFrom<long>(std::floor(timeInSeconds / frameDuration + 1e-9));
}

std::filesystem::path FrameData::spillFileFor(long frame) const
{
	if (!isIdentifier(instanceUuid)) {
		return {};
	}
	const std::string name = (instanceUuid.empty() ? std::string("frame") : instanceUuid) + "-" + std::to_string(frame) + ".ogfd";
	return spillDirectory_ / name;
}

bool FrameData::isSpilled(long frame) const noexcept
{
	auto it = records_.find(frame);
	return it != records_.end() && it->second.spilled;
}

void FrameData::removeSpillFiles()
{
	for (auto& [frame, record] : records_) {
		if (record.spilled) {
			std::error_code ec;
			std::filesystem::remove(spillFileFor(frame), ec);
		}
	}
}

bool FrameData::writeSpill(long frame, const Bytes& data) const
{
	std::error_code ec;
	std::filesystem::create_directories(spillDirectory_, ec);
	const std::filesystem::path file = spillFileFor(frame);
	return !file.empty() && writeSharedFile(file, data).ok();
}

Bytes FrameData::encode()
{
	Bytes out;
	ByteWriter w(out);
	w.raw(kMagic);
	const bool wide = header.size() > std::numeric_limits<std::uint16_t>::max() || (!records_.empty() && (!std::in_range<std::int32_t>(records_.begin()->first) || !std::in_range<std::int32_t>(records_.rbegin()->first)));
	w.u16(wide ? kWideCodecVersion : kCodecVersion);
	w.u16(0);
	w.f64(frameDuration);
	w.str(isIdentifier(instanceUuid) ? instanceUuid : std::string());
	w.u32(static_cast<std::uint32_t>(std::min<std::size_t>(spillThreshold_, 0xFFFFFFFFu)));
	if (wide) {
		w.u32(static_cast<std::uint32_t>(header.size()));
	} else {
		w.u16(static_cast<std::uint16_t>(header.size()));
	}
	for (const auto& [key, value] : header) {
		w.str(key);
		writeValue(w, value);
	}
	w.u32(static_cast<std::uint32_t>(records_.size()));
	const bool canSpill = !spillDirectory_.empty() && spillThreshold_ != kNeverSpill;
	for (auto& [frame, record] : records_) {
		const auto index = static_cast<std::uint64_t>(static_cast<std::int64_t>(frame));
		w.u32(static_cast<std::uint32_t>(index & 0xFFFFFFFFu));
		if (wide) {
			w.u32(static_cast<std::uint32_t>(index >> 32));
		}
		const bool large = record.length > spillThreshold_;
		if (record.loaded && canSpill && large) {
			if (writeSpill(frame, record.data)) {
				record.spilled = true;
			}
		}
		if (record.spilled && (canSpill || !record.loaded)) {
			w.u8(1);
			w.u32(static_cast<std::uint32_t>(record.length));
		} else {
			w.u8(0);
			w.bytes(record.data);
		}
	}
	return out;
}

Error FrameData::decode(std::span<const std::uint8_t> bytes, const std::filesystem::path& spillDirectory, FrameData& out)
{
	auto fail = [](const char* why) { return Error::make(ErrorCode::Codec, "The frame data is unreadable", why); };
	ByteReader r(bytes);
	std::uint16_t version = 0;
	std::uint16_t reserved = 0;
	FrameData result;
	result.spillDirectory_ = spillDirectory;
	std::uint32_t threshold = 0;
	std::uint32_t headerCount = 0;
	if (!r.magic(kMagic) || !r.u16(version) || !r.u16(reserved) || !r.f64(result.frameDuration) || !r.str(result.instanceUuid) || !r.u32(threshold)) {
		return fail("truncated header");
	}
	if (version != kCodecVersion && version != kWideCodecVersion) {
		return fail("another codec version");
	}
	const bool wide = version == kWideCodecVersion;
	std::uint16_t narrowCount = 0;
	if (wide ? !r.u32(headerCount) : !r.u16(narrowCount)) {
		return fail("truncated header");
	}
	if (!wide) {
		headerCount = narrowCount;
	}
	// Such a name could reach a file outside the spill folder, so its files are out of reach.
	const bool reachesSpills = isIdentifier(result.instanceUuid);
	if (!reachesSpills) {
		result.instanceUuid.clear();
	}
	result.spillThreshold_ = threshold == 0xFFFFFFFFu ? kNeverSpill : threshold;
	for (std::uint32_t i = 0; i < headerCount; ++i) {
		std::string key;
		Value value;
		if (!r.str(key) || !readValue(r, value)) {
			return fail("truncated header entry");
		}
		result.header[std::move(key)] = std::move(value);
	}
	std::uint32_t count = 0;
	if (!r.u32(count)) {
		return fail("truncated record count");
	}
	for (std::uint32_t i = 0; i < count; ++i) {
		std::uint32_t low = 0;
		std::uint32_t high = 0;
		std::uint8_t spilled = 0;
		if (!r.u32(low) || (wide && !r.u32(high)) || !r.u8(spilled)) {
			return fail("truncated record");
		}
		const std::int64_t index = wide ? static_cast<std::int64_t>((static_cast<std::uint64_t>(high) << 32) | low) : static_cast<std::int32_t>(low);
		const auto frame = static_cast<long>(index);
		if (frame != index) {
			return fail("a frame index above this system's range");
		}
		Record record;
		if (spilled != 0) {
			std::uint32_t length = 0;
			if (!r.u32(length)) {
				return fail("truncated marker");
			}
			record.spilled = true;
			record.loaded = false;
			record.length = length;
		} else {
			if (!r.bytes(record.data)) {
				return fail("truncated record data");
			}
			record.length = record.data.size();
		}
		if (record.spilled && !reachesSpills) {
			continue;
		}
		result.records_[frame] = std::move(record);
	}
	result.dirty_ = false;
	out = std::move(result);
	return Error::none();
}

OFXGRIP_NAMESPACE_END
