// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Divider.hpp>

#include <algorithm>
#include <cmath>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr std::string_view kWidthKey = "width";
constexpr std::string_view kMarginTopKey = "margintop";
constexpr std::string_view kMarginBottomKey = "marginbottom";
constexpr std::string_view kBoxCharacter = "\xE2\x94\x80";

const Value* numberAt(const std::map<std::string, Value>& meta, std::string_view key)
{
	const auto found = meta.find(std::string(key));
	if (found == meta.end()) {
		return nullptr;
	}
	const Value& value = found->second;
	return value.is<double>() || value.is<int>() ? &value : nullptr;
}

std::uint16_t margin(const Value& value)
{
	return static_cast<std::uint16_t>(std::clamp(std::lround(value.toDouble()), 0L, 65535L));
}

}  // namespace

DividerLayout DividerLayout::fromMeta(const std::map<std::string, Value>& meta)
{
	DividerLayout layout;
	if (const Value* width = numberAt(meta, kWidthKey)) {
		layout.width = std::clamp(width->toDouble(layout.width), 0.0, 1.0);
	}
	if (const Value* top = numberAt(meta, kMarginTopKey)) {
		layout.marginTop = margin(*top);
	}
	if (const Value* bottom = numberAt(meta, kMarginBottomKey)) {
		layout.marginBottom = margin(*bottom);
	}
	return layout;
}

void DividerLayout::setHeight(int total) noexcept
{
	const int margins = std::clamp(total - static_cast<int>(kLineHeight), 0, 2 * 65535);
	marginTop = static_cast<std::uint16_t>(margins / 2);
	marginBottom = static_cast<std::uint16_t>(margins - margins / 2);
}

std::string DividerLayout::labelLine(std::size_t fullLength) const
{
	const double scaled = std::round(std::clamp(width, 0.0, 1.0) * static_cast<double>(fullLength));
	const std::size_t count = std::max<std::size_t>(1, static_cast<std::size_t>(scaled));
	std::string line;
	line.reserve(count * kBoxCharacter.size());
	for (std::size_t i = 0; i < count; ++i) {
		line += kBoxCharacter;
	}
	return line;
}

void DividerLayout::writeMeta(std::map<std::string, Value>& meta) const
{
	meta[std::string(kWidthKey)] = Value(width);
	meta[std::string(kMarginTopKey)] = Value(static_cast<int>(marginTop));
	meta[std::string(kMarginBottomKey)] = Value(static_cast<int>(marginBottom));
}

OFXGRIP_NAMESPACE_END
