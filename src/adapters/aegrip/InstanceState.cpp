// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/InstanceState.hpp>

#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

void InstanceState::encode(ByteWriter& writer) const
{
	writer.u32(static_cast<std::uint32_t>(entries.size()));
	for (const auto& [key, bytes] : entries) {
		writer.str(key);
		writer.bytes(bytes);
	}
}

bool InstanceState::decode(ByteReader& reader, std::uint16_t, InstanceState& out)
{
	std::uint32_t count = 0;
	if (!reader.u32(count)) {
		return false;
	}
	// The count comes from a file, so it reserves nothing.
	for (std::uint32_t i = 0; i < count; ++i) {
		std::string key;
		Bytes bytes;
		if (!reader.str(key) || !reader.bytes(bytes)) {
			return false;
		}
		out.entries.insert_or_assign(std::move(key), std::move(bytes));
	}
	return true;
}

OFXGRIP_AEGRIP_NAMESPACE_END
