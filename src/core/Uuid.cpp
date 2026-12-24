// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Uuid.hpp>

#include <cstdint>
#include <cstdio>
#include <random>

OFXGRIP_NAMESPACE_BEGIN

std::string makeUuid()
{
	static thread_local std::mt19937_64 engine{std::random_device{}()};
	std::uniform_int_distribution<std::uint64_t> dist;
	const std::uint64_t a = dist(engine);
	const std::uint64_t b = dist(engine);
	char buffer[40];
	std::snprintf(buffer, sizeof buffer, "%08X-%04X-4%03X-%04X-%012llX", static_cast<unsigned>(a >> 32), static_cast<unsigned>((a >> 16) & 0xFFFF), static_cast<unsigned>(a & 0xFFF),
	              static_cast<unsigned>(0x8000 | ((b >> 48) & 0x3FFF)), static_cast<unsigned long long>(b & 0xFFFFFFFFFFFFull));
	return buffer;
}

OFXGRIP_NAMESPACE_END
