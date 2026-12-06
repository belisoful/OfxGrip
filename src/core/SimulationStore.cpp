// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/SimulationStore.hpp>

#include <ofxgrip/core/Codec.hpp>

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

std::optional<BodyTransforms> MemorySimulationStore::transformsAt(long step) const
{
	std::lock_guard<std::mutex> lock(mutex_);
	const auto it = steps_.find(step);
	if (it == steps_.end()) {
		return std::nullopt;
	}
	return it->second;
}

void MemorySimulationStore::setTransforms(long step, const BodyTransforms& transforms)
{
	if (transforms.empty()) {
		return;
	}
	std::lock_guard<std::mutex> lock(mutex_);
	steps_[step] = transforms;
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

std::optional<BodyTransforms> FrameDataSimulationStore::transformsAt(long step) const
{
	if (step == kSignatureRecord) {
		return std::nullopt;
	}
	std::optional<Bytes> record;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		record = frameData_.at(step);
	}
	BodyTransforms out;
	if (!record || decodeBodyTransforms(*record, out)) {
		return std::nullopt;
	}
	return out;
}

void FrameDataSimulationStore::setTransforms(long step, const BodyTransforms& transforms)
{
	if (transforms.empty() || step == kSignatureRecord) {
		return;
	}
	Bytes record = encodeBodyTransforms(transforms);
	std::lock_guard<std::mutex> lock(mutex_);
	frameData_.set(step, std::move(record));
}

void FrameDataSimulationStore::invalidate()
{
	std::lock_guard<std::mutex> lock(mutex_);
	std::optional<Bytes> signature = frameData_.at(kSignatureRecord);
	frameData_.clear();
	if (signature) {
		frameData_.set(kSignatureRecord, std::move(*signature));
	}
}

void FrameDataSimulationStore::invalidateIfSignatureChanged(std::string_view signature)
{
	std::lock_guard<std::mutex> lock(mutex_);
	const std::optional<Bytes> stored = frameData_.at(kSignatureRecord);
	if (stored && std::string_view(reinterpret_cast<const char*>(stored->data()), stored->size()) == signature) {
		return;
	}
	frameData_.clear();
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
