// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/SimulationStore.hpp>

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/Uuid.hpp>

#include <bit>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr std::string_view kMagic = "OGBT";
constexpr std::uint32_t kVersion = 1;
constexpr std::uint32_t kMaximumBodies = 1'000'000;

Error malformed()
{
	return Error::make(ErrorCode::Codec, "The bytes are not body transforms");
}

/*! Whether a record is this text. No record is none. */
bool isText(const std::optional<Bytes>& record, std::string_view text) noexcept
{
	return record && std::string_view(reinterpret_cast<const char*>(record->data()), record->size()) == text;
}

}  // namespace

Bytes encodeBodyTransforms(const BodyTransforms& transforms)
{
	Bytes out;
	ByteWriter w(out);
	w.raw(kMagic);
	w.u32(kVersion);
	w.u32(static_cast<std::uint32_t>(transforms.size()));
	for (const auto& [name, m] : transforms) {
		w.str(name);
		for (const Float4& c : m.columns) {
			for (float v : {c.x, c.y, c.z, c.w}) {
				w.u32(std::bit_cast<std::uint32_t>(v));
			}
		}
	}
	return out;
}

Error decodeBodyTransforms(std::span<const std::uint8_t> bytes, BodyTransforms& out)
{
	out.clear();
	ByteReader r(bytes);
	std::uint32_t version = 0;
	std::uint32_t count = 0;
	if (!r.magic(kMagic) || !r.u32(version)) {
		return malformed();
	}
	if (version != kVersion) {
		return Error::make(ErrorCode::Codec, "The body transforms have a version this build does not read").with("version", std::to_string(version));
	}
	if (!r.u32(count) || count > kMaximumBodies) {
		return malformed();
	}
	BodyTransforms value;
	for (std::uint32_t i = 0; i < count; ++i) {
		std::string name;
		if (!r.str(name)) {
			return malformed();
		}
		Float4x4 m;
		for (Float4& c : m.columns) {
			float* fields[4] = {&c.x, &c.y, &c.z, &c.w};
			for (float* f : fields) {
				std::uint32_t raw = 0;
				if (!r.u32(raw)) {
					return malformed();
				}
				*f = std::bit_cast<float>(raw);
			}
		}
		value[std::move(name)] = m;
	}
	out = std::move(value);
	return Error::none();
}

std::optional<BodyTransforms> MemorySimulationStore::transformsAt(long step, std::optional<std::string_view> signature) const
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (signature && signature_ != *signature) {
		return std::nullopt;
	}
	const auto it = steps_.find(step);
	if (it == steps_.end()) {
		return std::nullopt;
	}
	return it->second;
}

void MemorySimulationStore::setTransforms(long step, const BodyTransforms& transforms, std::optional<std::string_view> signature)
{
	if (transforms.empty()) {
		return;
	}
	std::lock_guard<std::mutex> lock(mutex_);
	if (signature && !signature_) {
		signature_ = std::string(*signature);
	}
	if (!signature || *signature_ == *signature) {
		steps_[step] = transforms;
	}
}

void MemorySimulationStore::invalidate()
{
	std::lock_guard<std::mutex> lock(mutex_);
	steps_.clear();
}

void MemorySimulationStore::invalidateIfSignatureChanged(std::string_view signature)
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (signature_ && *signature_ == signature) {
		return;
	}
	steps_.clear();
	signature_ = std::string(signature);
}

std::optional<BodyTransforms> FrameDataSimulationStore::transformsAt(long step, std::optional<std::string_view> signature) const
{
	if (step == kSignatureRecord) {
		return std::nullopt;
	}
	std::optional<Bytes> record;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (signature && !isText(frameData_.at(kSignatureRecord), *signature)) {
			return std::nullopt;
		}
		record = frameData_.at(step);
	}
	BodyTransforms out;
	if (!record || decodeBodyTransforms(*record, out)) {
		return std::nullopt;
	}
	return out;
}

void FrameDataSimulationStore::setTransforms(long step, const BodyTransforms& transforms, std::optional<std::string_view> signature)
{
	if (transforms.empty() || step == kSignatureRecord) {
		return;
	}
	Bytes record = encodeBodyTransforms(transforms);
	std::lock_guard<std::mutex> lock(mutex_);
	if (signature && !frameData_.has(kSignatureRecord)) {
		frameData_.set(kSignatureRecord, Bytes(signature->begin(), signature->end()));
	}
	if (!signature || isText(frameData_.at(kSignatureRecord), *signature)) {
		frameData_.set(step, std::move(record));
	}
}

void FrameDataSimulationStore::forget()
{
	FrameData empty;
	empty.frameDuration = frameData_.frameDuration;
	empty.instanceUuid = makeUuid();
	empty.header = std::move(frameData_.header);
	empty.setSpillDirectory(frameData_.spillDirectory());
	empty.setSpillThreshold(frameData_.spillThreshold());
	if (frameData_.size() > 0) {
		// The steps left, which is a change to save.
		empty.set(kSignatureRecord, {});
		empty.remove(kSignatureRecord);
	}
	frameData_ = std::move(empty);
}

void FrameDataSimulationStore::invalidate()
{
	std::lock_guard<std::mutex> lock(mutex_);
	std::optional<Bytes> signature = frameData_.at(kSignatureRecord);
	forget();
	if (signature) {
		frameData_.set(kSignatureRecord, std::move(*signature));
	}
}

void FrameDataSimulationStore::invalidateIfSignatureChanged(std::string_view signature)
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (isText(frameData_.at(kSignatureRecord), signature)) {
		return;
	}
	forget();
	frameData_.set(kSignatureRecord, Bytes(signature.begin(), signature.end()));
}

std::optional<std::string> FrameDataSimulationStore::signature() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	const std::optional<Bytes> stored = frameData_.at(kSignatureRecord);
	if (!stored) {
		return std::nullopt;
	}
	return std::string(stored->begin(), stored->end());
}

OFXGRIP_NAMESPACE_END
