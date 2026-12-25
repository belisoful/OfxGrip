// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/InstanceStateCodec.hpp>

#include <ofxgrip/core/Plist.hpp>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr const char* kStatePrefix = "OGST1:";

}  // namespace

std::string encodeInstanceState(const std::map<std::string, Bytes>& blobs)
{
	Bytes raw;
	for (const auto& [key, data] : blobs) {
		const std::uint16_t klen = static_cast<std::uint16_t>(key.size());
		raw.push_back(static_cast<std::uint8_t>(klen & 0xFF));
		raw.push_back(static_cast<std::uint8_t>(klen >> 8));
		raw.insert(raw.end(), key.begin(), key.end());
		const std::uint32_t dlen = static_cast<std::uint32_t>(data.size());
		for (int i = 0; i < 4; ++i) {
			raw.push_back(static_cast<std::uint8_t>((dlen >> (8 * i)) & 0xFF));
		}
		raw.insert(raw.end(), data.begin(), data.end());
	}
	return std::string(kStatePrefix) + base64Encode(raw);
}

bool decodeInstanceState(std::string_view text, std::map<std::string, Bytes>& blobs)
{
	blobs.clear();
	if (text.empty()) {
		return true;
	}
	const std::string_view prefix(kStatePrefix);
	if (text.substr(0, prefix.size()) != prefix) {
		return false;
	}
	Bytes raw;
	if (!base64Decode(text.substr(prefix.size()), raw)) {
		return false;
	}
	std::size_t pos = 0;
	while (pos < raw.size()) {
		if (pos + 2 > raw.size()) {
			return false;
		}
		const std::size_t klen = raw[pos] | (static_cast<std::size_t>(raw[pos + 1]) << 8);
		pos += 2;
		if (pos + klen + 4 > raw.size()) {
			return false;
		}
		std::string key(reinterpret_cast<const char*>(raw.data() + pos), klen);
		pos += klen;
		std::uint32_t dlen = 0;
		for (int i = 0; i < 4; ++i) {
			dlen |= static_cast<std::uint32_t>(raw[pos + static_cast<std::size_t>(i)]) << (8 * i);
		}
		pos += 4;
		if (pos + dlen > raw.size()) {
			return false;
		}
		blobs[key] = Bytes(raw.begin() + static_cast<std::ptrdiff_t>(pos), raw.begin() + static_cast<std::ptrdiff_t>(pos + dlen));
		pos += dlen;
	}
	return true;
}

OFXGRIP_NAMESPACE_END
