// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/Instance.hpp>

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/Uuid.hpp>

#include <string_view>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

// Flat form, little-endian: "AESQ", u16 form version, the identifier, the author's flat form or
// nothing. The author's form carries its own version and checksum (FlatType).
constexpr std::string_view kMagic = "AESQ";
constexpr std::uint16_t kFormVersion = 1;

}  // namespace

Instance::Instance(std::shared_ptr<const FlatType> type) : id_(makeUuid()), type_(std::move(type))
{
	if (type_ != nullptr) {
		data_ = type_->make();
	}
}

Instance Instance::create(std::shared_ptr<const FlatType> type)
{
	return Instance(std::move(type));
}

Instance Instance::restore(std::span<const std::uint8_t> bytes, std::shared_ptr<const FlatType> type, Error* problem)
{
	Instance instance(std::move(type));
	const auto report = [problem](Error error) {
		if (problem != nullptr) {
			*problem = std::move(error);
		}
	};
	report(Error::none());

	ByteReader reader(bytes);
	std::uint16_t form = 0;
	std::string id;
	Bytes data;
	if (!reader.magic(kMagic) || !reader.u16(form) || form != kFormVersion || !reader.str(id) || !reader.bytes(data) || !reader.done() || id.empty()) {
		report(Error::make(ErrorCode::Codec, "The effect's stored data cannot be read.", "the sequence data is damaged or has a newer form"));
		return instance;
	}
	instance.id_ = std::move(id);
	instance.restored_ = true;
	if (data.empty()) {
		return instance;
	}
	if (instance.type_ == nullptr) {
		instance.kept_ = std::move(data);
		return instance;
	}
	std::uint16_t version = 0;
	Result<std::shared_ptr<void>> value = instance.type_->unflatten(data, &version);
	if (!value.ok()) {
		instance.kept_ = std::move(data);
		report(value.error());
		return instance;
	}
	instance.data_ = std::move(value.value());
	instance.storedVersion_ = version;
	return instance;
}

Bytes Instance::flatten() const
{
	Bytes out;
	ByteWriter writer(out);
	writer.raw(kMagic);
	writer.u16(kFormVersion);
	writer.str(id_);
	if (!kept_.empty() || data_ == nullptr) {
		writer.bytes(kept_);
	} else {
		writer.bytes(type_->flatten(data_.get()));
	}
	return out;
}

std::shared_ptr<const void> Instance::share() const
{
	shared_->store(true, std::memory_order_relaxed);
	return data_;
}

void Instance::takeOwnId()
{
	if (restored_) {
		id_ = makeUuid();
		restored_ = false;
	}
}

const void* Instance::checked(TypeKey key) const
{
	if (type_ == nullptr || type_->key() != key) {
		throw OfxGripException(Error::make(ErrorCode::Failed, "The effect failed.", "the sequence data is of another type than the descriptor declares"));
	}
	return data_.get();
}

void* Instance::editable(TypeKey key)
{
	(void)checked(key);
	if (shared_->load(std::memory_order_relaxed)) {
		data_ = type_->copy(data_.get());
		shared_->store(false, std::memory_order_relaxed);
	}
	kept_.clear();
	return data_.get();
}

OFXGRIP_AEGRIP_NAMESPACE_END
