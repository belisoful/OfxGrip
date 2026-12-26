// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ParameterType.hpp>

#include <array>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr std::array<std::pair<ParameterType, std::string_view>, 38> kTypeNames{{
	{ParameterType::None, "none"},
	{ParameterType::Angle, "angle"},
	{ParameterType::RGBA, "rgba"},
	{ParameterType::RGB, "rgb"},
	{ParameterType::Custom, "custom"},
	{ParameterType::Float, "float"},
	{ParameterType::FontMenu, "font"},
	{ParameterType::Gradient, "gradient"},
	{ParameterType::Help, "help"},
	{ParameterType::Histogram, "histogram"},
	{ParameterType::ImageRef, "imageref"},
	{ParameterType::Int, "integer"},
	{ParameterType::PathID, "path"},
	{ParameterType::Percent, "percent"},
	{ParameterType::Point, "point"},
	{ParameterType::Menu, "menu"},
	{ParameterType::PushButton, "button"},
	{ParameterType::String, "string"},
	{ParameterType::Toggle, "toggle"},
	{ParameterType::Group, "group"},
	{ParameterType::Point3D, "point3d"},
	{ParameterType::Blob, "bytes"},
	{ParameterType::Curves, "curves"},
	{ParameterType::Section, "section"},
	{ParameterType::Random, "random"},
	{ParameterType::Capsule, "capsule"},
	{ParameterType::Banner, "banner"},
	{ParameterType::Presets, "presets"},
	{ParameterType::Status, "status"},
	{ParameterType::Progress, "progress"},
	{ParameterType::Switch, "switch"},
	{ParameterType::Divider, "divider"},
	{ParameterType::WebView, "webview"},
	{ParameterType::VideoView, "videoview"},
	{ParameterType::LiveImage, "liveimage"},
	{ParameterType::TrackingOpacity, "trackingopacity"},
	{ParameterType::Analyzer, "analyzer"},
	{ParameterType::ObjectTracker, "objecttracker"},
}};

constexpr std::array<std::pair<std::string_view, ParameterType>, 6> kTypeAliases{{
	{"int", ParameterType::Int},
	{"bool", ParameterType::Toggle},
	{"boolean", ParameterType::Toggle},
	{"choice", ParameterType::Menu},
	{"double", ParameterType::Float},
	{"pushbutton", ParameterType::PushButton},
}};

}  // namespace

std::string_view toString(ParameterType type) noexcept
{
	for (const auto& [t, name] : kTypeNames) {
		if (t == type) {
			return name;
		}
	}
	return "none";
}

bool parseParameterType(std::string_view text, ParameterType& out) noexcept
{
	for (const auto& [t, name] : kTypeNames) {
		if (name == text) {
			out = t;
			return true;
		}
	}
	for (const auto& [alias, t] : kTypeAliases) {
		if (alias == text) {
			out = t;
			return true;
		}
	}
	return false;
}

bool parameterTypeHasValue(ParameterType type) noexcept
{
	switch (type) {
	case ParameterType::None:
	case ParameterType::Help:
	case ParameterType::PushButton:
	case ParameterType::Group:
	case ParameterType::Section:
	case ParameterType::Capsule:
	case ParameterType::Banner:
	case ParameterType::Divider:
	case ParameterType::WebView:
	case ParameterType::VideoView:
	case ParameterType::LiveImage:
	case ParameterType::Analyzer:
		return false;
	default:
		return true;
	}
}

int parameterTypeDimensions(ParameterType type) noexcept
{
	switch (type) {
	case ParameterType::Float:
	case ParameterType::Int:
	case ParameterType::Angle:
	case ParameterType::Percent:
	case ParameterType::Toggle:
	case ParameterType::Switch:
	case ParameterType::Menu:
	case ParameterType::Presets:
	case ParameterType::Random:
	case ParameterType::Progress:
	case ParameterType::TrackingOpacity:
		return 1;
	case ParameterType::Point:
		return 2;
	case ParameterType::Point3D:
	case ParameterType::RGB:
		return 3;
	case ParameterType::RGBA:
		return 4;
	default:
		return 0;
	}
}

OFXGRIP_NAMESPACE_END
