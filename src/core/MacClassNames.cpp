// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/MacClassNames.hpp>

#include <mutex>

OFXGRIP_NAMESPACE_BEGIN

namespace {

std::mutex& prefixMutex()
{
	static std::mutex mutex;
	return mutex;
}

std::string& prefixStorage()
{
	static std::string prefix;
	return prefix;
}

bool isAsciiAlphanumeric(char c)
{
	return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
}

}  // namespace

std::string macClassPrefixFor(std::string_view bundleIdentifier, std::string_view version)
{
	std::string prefix = "OG_";
	for (const std::string_view part : {bundleIdentifier, version}) {
		for (const char c : part) {
			prefix.push_back(isAsciiAlphanumeric(c) ? c : '_');
		}
		prefix.push_back('_');
	}
	return prefix;
}

void setMacClassPrefix(std::string_view prefix)
{
	const std::lock_guard<std::mutex> lock(prefixMutex());
	prefixStorage() = std::string(prefix);
}

std::string macClassPrefix()
{
	const std::lock_guard<std::mutex> lock(prefixMutex());
	return prefixStorage();
}

std::string macClassName(std::string_view name)
{
	return macClassPrefix() + std::string(name);
}

OFXGRIP_NAMESPACE_END
