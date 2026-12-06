// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/CustomInterpolation.hpp>

#include <ofxgrip/core/Curve.hpp>
#include <ofxgrip/core/Gradient.hpp>
#include <ofxgrip/core/Histogram.hpp>
#include <ofxgrip/core/Path.hpp>
#include <ofxgrip/core/Plist.hpp>

#include <algorithm>
#include <cmath>

OFXGRIP_NAMESPACE_BEGIN

namespace {

bool hasMagic(const Bytes& bytes, std::string_view magic)
{
	return bytes.size() >= magic.size() && std::equal(magic.begin(), magic.end(), bytes.begin(), [](char m, std::uint8_t b) { return static_cast<std::uint8_t>(m) == b; });
}

CustomValueKind kindOf(const Bytes& bytes)
{
	if (hasMagic(bytes, "OGVD")) {
		return CustomValueKind::Dictionary;
	}
	if (hasMagic(bytes, "OGPD")) {
		return CustomValueKind::Path;
	}
	if (hasMagic(bytes, "OGCS")) {
		return CustomValueKind::CurveSet;
	}
	if (hasMagic(bytes, "OGGR")) {
		return CustomValueKind::Gradient;
	}
	if (hasMagic(bytes, "OGHL")) {
		return CustomValueKind::Histogram;
	}
	return CustomValueKind::Unknown;
}

template <typename T, typename Blend>
bool blendAs(const Bytes& left, const Bytes& right, std::string& out, Blend blend)
{
	T a;
	T b;
	if (T::decode(left, a) || T::decode(right, b)) {
		return false;
	}
	out = base64Encode(blend(a, b).encode());
	return true;
}

}  // namespace

CustomValueKind customValueKind(std::string_view text)
{
	Bytes bytes;
	if (text.empty() || !base64Decode(text, bytes)) {
		return CustomValueKind::Unknown;
	}
	return kindOf(bytes);
}

std::string interpolateCustomText(std::string_view left, std::string_view right, double amount, const ValueDictionary::CustomInterpolator& custom)
{
	const double weight = std::isfinite(amount) ? std::clamp(amount, 0.0, 1.0) : 0.0;
	const std::string fallback(weight >= 1.0 ? right : left);
	Bytes a;
	Bytes b;
	if (left.empty() || right.empty() || !base64Decode(left, a) || !base64Decode(right, b)) {
		return fallback;
	}
	const CustomValueKind kind = kindOf(a);
	if (kind != kindOf(b)) {
		return fallback;
	}
	std::string out;
	bool blended = false;
	switch (kind) {
	case CustomValueKind::Dictionary:
		blended = blendAs<ValueDictionary>(a, b, out, [&](const ValueDictionary& l, const ValueDictionary& r) { return l.interpolated(r, weight, custom); });
		break;
	case CustomValueKind::Path:
		blended = blendAs<PathData>(a, b, out, [&](const PathData& l, const PathData& r) { return l.interpolated(r, weight); });
		break;
	case CustomValueKind::CurveSet:
		blended = blendAs<CurveSet>(a, b, out, [&](const CurveSet& l, const CurveSet& r) { return l.interpolated(r, weight); });
		break;
	case CustomValueKind::Gradient:
		blended = blendAs<GradientData>(a, b, out, [&](const GradientData& l, const GradientData& r) { return l.interpolated(r, weight); });
		break;
	case CustomValueKind::Histogram:
		blended = blendAs<HistogramLevels>(a, b, out, [&](const HistogramLevels& l, const HistogramLevels& r) { return l.interpolated(r, weight); });
		break;
	case CustomValueKind::Unknown:
		break;
	}
	return blended ? out : fallback;
}

OFXGRIP_NAMESPACE_END
