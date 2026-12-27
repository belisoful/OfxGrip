// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/FlatType.hpp>

#include <ofxgrip/core/Digest.hpp>

#include <algorithm>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

namespace {

// Flat form, little-endian: "GFLT", u16 form version, u16 type version, u32 payload length, payload,
// then the first 8 bytes of the SHA-256 of everything before them.
constexpr std::string_view kMagic = "GFLT";
constexpr std::uint16_t kFormVersion = 1;
constexpr std::size_t kChecksumSize = 8;

Error unreadable(const char* why)
{
	return Error::make(ErrorCode::Codec, "The stored data cannot be read.", why);
}

}  // namespace

Bytes FlatType::flatten(const void* value) const
{
	Bytes payload;
	ByteWriter payloadWriter(payload);
	encode(value, payloadWriter);

	Bytes out;
	ByteWriter writer(out);
	writer.raw(kMagic);
	writer.u16(kFormVersion);
	writer.u16(version());
	writer.bytes(payload);
	const Sha256Digest digest = sha256(out);
	out.insert(out.end(), digest.begin(), digest.begin() + kChecksumSize);
	return out;
}

Result<std::shared_ptr<void>> FlatType::unflatten(std::span<const std::uint8_t> bytes, std::uint16_t* storedVersion) const
{
	if (bytes.size() < kChecksumSize) {
		return unreadable("the data is too short");
	}
	const std::span<const std::uint8_t> body = bytes.first(bytes.size() - kChecksumSize);
	ByteReader reader(body);
	std::uint16_t form = 0;
	std::uint16_t type = 0;
	Bytes payload;
	if (!reader.magic(kMagic) || !reader.u16(form)) {
		return unreadable("the data has another form");
	}
	if (form != kFormVersion) {
		return unreadable("the form is newer than this version of OfxGrip").with("form", std::to_string(form));
	}
	const Sha256Digest digest = sha256(body);
	if (!std::equal(digest.begin(), digest.begin() + kChecksumSize, bytes.end() - static_cast<std::ptrdiff_t>(kChecksumSize))) {
		return unreadable("the checksum differs");
	}
	if (!reader.u16(type) || !reader.bytes(payload) || !reader.done()) {
		return unreadable("the data is cut off");
	}
	if (storedVersion != nullptr) {
		*storedVersion = type;
	}
	if (type > version()) {
		return unreadable("a newer version of the effect wrote the data").with("version", std::to_string(type));
	}
	std::shared_ptr<void> value = make();
	ByteReader payloadReader(payload);
	if (!decode(payloadReader, type, value.get()) || !payloadReader.done()) {
		return unreadable("the effect does not accept the data").with("version", std::to_string(type));
	}
	return value;
}

OFXGRIP_NAMESPACE_END
