// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/ParamDeclaration.hpp>

#include <ofxgrip/core/Codec.hpp>

#include "ofxParam.h"
#include "ofxParametricParam.h"

#include <algorithm>
#include <cmath>
#include <span>

OFXGRIP_NAMESPACE_BEGIN

const char* ofxParamTypeName(ParamType type) noexcept
{
	switch (type) {
	case ParamType::Double: return kOfxParamTypeDouble;
	case ParamType::Double2D: return kOfxParamTypeDouble2D;
	case ParamType::Double3D: return kOfxParamTypeDouble3D;
	case ParamType::Integer: return kOfxParamTypeInteger;
	case ParamType::Integer2D: return kOfxParamTypeInteger2D;
	case ParamType::Integer3D: return kOfxParamTypeInteger3D;
	case ParamType::RGB: return kOfxParamTypeRGB;
	case ParamType::RGBA: return kOfxParamTypeRGBA;
	case ParamType::Boolean: return kOfxParamTypeBoolean;
	case ParamType::Choice: return kOfxParamTypeChoice;
	case ParamType::StrChoice: return kOfxParamTypeStrChoice;
	case ParamType::String: return kOfxParamTypeString;
	case ParamType::Blob: return kOfxParamTypeBytes;
	case ParamType::Custom: return kOfxParamTypeCustom;
	case ParamType::Parametric: return kOfxParamTypeParametric;
	case ParamType::PushButton: return kOfxParamTypePushButton;
	case ParamType::Group: return kOfxParamTypeGroup;
	case ParamType::Page: return kOfxParamTypePage;
	}
	return "";
}

int paramDimensions(ParamType type) noexcept
{
	switch (type) {
	case ParamType::Double:
	case ParamType::Integer:
	case ParamType::Boolean:
	case ParamType::Choice:
		return 1;
	case ParamType::Double2D:
	case ParamType::Integer2D:
		return 2;
	case ParamType::Double3D:
	case ParamType::Integer3D:
	case ParamType::RGB:
		return 3;
	case ParamType::RGBA:
		return 4;
	default:
		return 0;
	}
}

bool paramIsInteger(ParamType type) noexcept
{
	switch (type) {
	case ParamType::Integer:
	case ParamType::Integer2D:
	case ParamType::Integer3D:
	case ParamType::Boolean:
	case ParamType::Choice:
		return true;
	default:
		return false;
	}
}

bool paramHasValue(ParamType type) noexcept
{
	switch (type) {
	case ParamType::Parametric:
	case ParamType::PushButton:
	case ParamType::Group:
	case ParamType::Page:
		return false;
	default:
		return true;
	}
}

const char* ofxDoubleTypeName(DoubleType type) noexcept
{
	switch (type) {
	case DoubleType::Plain: return kOfxParamDoubleTypePlain;
	case DoubleType::Scale: return kOfxParamDoubleTypeScale;
	case DoubleType::Angle: return kOfxParamDoubleTypeAngle;
	case DoubleType::RelativeTime: return kOfxParamDoubleTypeTime;
	case DoubleType::AbsoluteTime: return kOfxParamDoubleTypeAbsoluteTime;
	case DoubleType::X: return kOfxParamDoubleTypeX;
	case DoubleType::Y: return kOfxParamDoubleTypeY;
	case DoubleType::XY: return kOfxParamDoubleTypeXY;
	case DoubleType::XAbsolute: return kOfxParamDoubleTypeXAbsolute;
	case DoubleType::YAbsolute: return kOfxParamDoubleTypeYAbsolute;
	case DoubleType::XYAbsolute: return kOfxParamDoubleTypeXYAbsolute;
	}
	return kOfxParamDoubleTypePlain;
}

const char* ofxStringModeName(StringMode mode) noexcept
{
	switch (mode) {
	case StringMode::SingleLine: return kOfxParamStringIsSingleLine;
	case StringMode::MultiLine: return kOfxParamStringIsMultiLine;
	case StringMode::FilePath: return kOfxParamStringIsFilePath;
	case StringMode::DirectoryPath: return kOfxParamStringIsDirectoryPath;
	case StringMode::Label: return kOfxParamStringIsLabel;
	case StringMode::RichText: return kOfxParamStringIsRichTextFormat;
	}
	return kOfxParamStringIsSingleLine;
}

const char* ofxCacheInvalidationName(CacheInvalidation invalidation) noexcept
{
	switch (invalidation) {
	case CacheInvalidation::ValueChange: return kOfxParamInvalidateValueChange;
	case CacheInvalidation::ValueChangeToEnd: return kOfxParamInvalidateValueChangeToEnd;
	case CacheInvalidation::All: return kOfxParamInvalidateAll;
	}
	return kOfxParamInvalidateValueChange;
}

// ---- identifiers --------------------------------------------------------------------------------

Error ParameterIds::declare(const std::string& name, ParameterId id)
{
	const auto invalid = [&](const char* message) { return Error::make(ErrorCode::InvalidParameter, message).with("parameter", name).with("id", std::to_string(id)); };
	if (id == kParameterIdRoot) {
		return invalid("A parameter cannot have the identifier 0");
	}
	if (isReservedParameterId(id)) {
		return invalid("The identifiers from 9991 to 9999 belong to the framework");
	}
	if (id >= kParameterIdAssignedFirst) {
		return invalid("The framework assigns the identifiers from 0x80000000 on");
	}
	return record(name, id);
}

Error ParameterIds::record(const std::string& name, ParameterId id)
{
	const auto invalid = [&](const char* message) { return Error::make(ErrorCode::InvalidParameter, message).with("parameter", name).with("id", std::to_string(id)); };
	std::lock_guard<std::mutex> lock(mutex_);
	if (const auto it = byId_.find(id); it != byId_.end() && it->second != name) {
		return invalid("Two parameters have the same identifier").with("other", it->second);
	}
	if (const auto it = byName_.find(name); it != byName_.end() && it->second != id) {
		return invalid("A parameter has one identifier in every context");
	}
	byName_[name] = id;
	byId_[id] = name;
	return Error::none();
}

ParameterId ParameterIds::resolve(const std::string& name)
{
	std::lock_guard<std::mutex> lock(mutex_);
	const auto [it, added] = byName_.try_emplace(name, next_);
	if (added) {
		byId_[next_++] = name;
	}
	return it->second;
}

// ---- values -------------------------------------------------------------------------------------

namespace detail {

namespace {

int rounded(double value) noexcept
{
	return static_cast<int>(std::lround(value));
}

}  // namespace

std::vector<double> valueNumbers(const Value& value)
{
	if (const Point2D* p = value.tryAs<Point2D>()) {
		return {p->x, p->y};
	}
	if (const Point3D* p = value.tryAs<Point3D>()) {
		return {p->x, p->y, p->z};
	}
	if (const RGB* c = value.tryAs<RGB>()) {
		return {c->r, c->g, c->b};
	}
	if (const RGBA* c = value.tryAs<RGBA>()) {
		return {c->r, c->g, c->b, c->a};
	}
	return value.empty() ? std::vector<double>{} : std::vector<double>{value.toDouble(0.0)};
}

template <>
Value paramValue<Integer2D>(const Integer2D& value)
{
	return Value(Point2D{static_cast<double>(value.x), static_cast<double>(value.y)});
}
template <>
Value paramValue<Integer3D>(const Integer3D& value)
{
	return Value(Point3D{static_cast<double>(value.x), static_cast<double>(value.y), static_cast<double>(value.z)});
}
template <>
Value paramValue<PathData>(const PathData& value)
{
	return Value(value.toText());
}
template <>
double paramValueAs<double>(const Value& value, const double& fallback)
{
	return value.toDouble(fallback);
}
template <>
int paramValueAs<int>(const Value& value, const int& fallback)
{
	return value.toInt(fallback);
}
template <>
bool paramValueAs<bool>(const Value& value, const bool& fallback)
{
	return value.toBool(fallback);
}
template <>
Integer2D paramValueAs<Integer2D>(const Value& value, const Integer2D& fallback)
{
	const Point2D* p = value.tryAs<Point2D>();
	return p != nullptr ? Integer2D{rounded(p->x), rounded(p->y)} : fallback;
}
template <>
Integer3D paramValueAs<Integer3D>(const Value& value, const Integer3D& fallback)
{
	const Point3D* p = value.tryAs<Point3D>();
	return p != nullptr ? Integer3D{rounded(p->x), rounded(p->y), rounded(p->z)} : fallback;
}
template <>
PathData paramValueAs<PathData>(const Value& value, const PathData& fallback)
{
	const auto* text = value.tryAs<std::string>();
	PathData path;
	return text != nullptr && !text->empty() && PathData::fromText(*text, path).ok() ? path : fallback;
}

}  // namespace detail

// ---- curve samples ------------------------------------------------------------------------------

std::string curveSamplesKey(std::string_view name)
{
	return "ofxgrip.curve." + std::string(name);
}

Bytes encodeCurveSamples(Point2D range, const std::vector<std::vector<double>>& curves)
{
	Bytes out;
	ByteWriter w(out);
	w.f64(range.x);
	w.f64(range.y);
	w.u32(static_cast<std::uint32_t>(curves.size()));
	w.u32(curves.empty() ? 0 : static_cast<std::uint32_t>(curves.front().size()));
	for (const std::vector<double>& curve : curves) {
		for (double v : curve) {
			w.f64(v);
		}
	}
	return out;
}

std::optional<double> curveSampleAt(const Bytes& samples, int curve, double position)
{
	constexpr std::size_t kHeader = 24;
	ByteReader r(samples);
	Point2D range;
	std::uint32_t curves = 0;
	std::uint32_t count = 0;
	if (!r.f64(range.x) || !r.f64(range.y) || !r.u32(curves) || !r.u32(count)) {
		return std::nullopt;
	}
	if (curve < 0 || static_cast<std::uint32_t>(curve) >= curves || count == 0 || samples.size() != kHeader + std::size_t{curves} * count * 8) {
		return std::nullopt;
	}
	const double span = range.y - range.x;
	const double at = span > 0.0 && std::isfinite(position) ? std::clamp((position - range.x) / span, 0.0, 1.0) * (count - 1) : 0.0;
	const auto low = static_cast<std::size_t>(at);
	const std::size_t high = std::min<std::size_t>(low + 1, count - 1);
	const auto value = [&](std::size_t index) {
		double v = 0;
		const std::size_t offset = kHeader + (static_cast<std::size_t>(curve) * count + index) * 8;
		ByteReader entry(std::span<const std::uint8_t>(samples).subspan(offset));
		entry.f64(v);
		return v;
	};
	const double t = at - static_cast<double>(low);
	return value(low) * (1.0 - t) + value(high) * t;
}

double ParametricParam::in(const RenderSnapshot& snapshot, int curve, double position) const
{
	const Bytes* samples = snapshot.extra(curveSamplesKey(name));
	return samples != nullptr ? curveSampleAt(*samples, curve, position).value_or(position) : position;
}

OFXGRIP_NAMESPACE_END
