// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/Interact.hpp>

#include <ofxgrip/core/Plist.hpp>

#include <cmath>

OFXGRIP_NAMESPACE_BEGIN

bool EffectOverlayParameters::getPoint(ParameterId id, Time time, Point2D& out)
{
	Value value;
	if (!effect_.services().parameters().get(id, time, value).ok()) {
		return false;
	}
	if (const Point2D* p = value.tryAs<Point2D>()) {
		out = *p;
		return true;
	}
	if (const Point3D* p = value.tryAs<Point3D>()) {
		out = {p->x, p->y};
		return true;
	}
	return false;
}

bool EffectOverlayParameters::setPoint(ParameterId id, Time time, const Point2D& value)
{
	return write(id, time, Value(value));
}

bool EffectOverlayParameters::getNumber(ParameterId id, Time time, double& out)
{
	Value value;
	if (!effect_.services().parameters().get(id, time, value).ok()) {
		return false;
	}
	if (value.is<std::string>() || value.is<Bytes>() || value.empty()) {
		return false;
	}
	out = value.toDouble();
	return true;
}

bool EffectOverlayParameters::setNumber(ParameterId id, Time time, double value)
{
	const ParameterSpec* spec = effect_.services().parameters().spec(id);
	if (spec != nullptr && spec->type == ParameterType::Int) {
		return write(id, time, Value(static_cast<int>(std::lround(value))));
	}
	return write(id, time, Value(value));
}

bool EffectOverlayParameters::getPath(ParameterId id, Time time, PathData& out)
{
	Value value;
	if (!effect_.services().parameters().get(id, time, value).ok()) {
		return false;
	}
	Bytes bytes;
	if (const Bytes* b = value.tryAs<Bytes>()) {
		bytes = *b;
	} else if (const std::string* s = value.tryAs<std::string>()) {
		if (!base64Decode(*s, bytes)) {
			return false;
		}
	} else {
		return false;
	}
	if (bytes.empty()) {
		out = PathData();
		return true;
	}
	return PathData::decode(bytes, out).ok();
}

bool EffectOverlayParameters::setPath(ParameterId id, Time time, const PathData& value)
{
	const ParameterSpec* spec = effect_.services().parameters().spec(id);
	if (spec == nullptr) {
		return false;
	}
	if (spec->type == ParameterType::Blob) {
		return write(id, time, Value(value.encode()));
	}
	return write(id, time, Value(base64Encode(value.encode())));
}

bool EffectOverlayParameters::write(ParameterId id, Time time, const Value& value)
{
	// A drag on a parameter without keys changes its value. A keyframe at the drag's time is
	// written only when the parameter is already animated, as the host's own controls do.
	ParameterService& parameters = effect_.services().parameters();
	int keys = 0;
	if (parameters.keyframeCount(id, keys).ok() && keys > 0) {
		return parameters.set(id, time, value).ok();
	}
	return parameters.setCurrent(id, value).ok();
}

bool EffectOverlayParameters::hostDrawsHandle(ParameterId id)
{
	if (!effect_.services().profile().has(Quirk::NativeXYHandles)) {
		return false;
	}
	const ParameterSpec* spec = effect_.services().parameters().spec(id);
	return spec != nullptr && spec->type == ParameterType::Point;
}

OFXGRIP_NAMESPACE_END
