// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Scene.hpp>

#include <ofxgrip/core/Codec.hpp>

#include <bit>
#include <cmath>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr std::string_view kMagic = "OGSC";
constexpr std::uint32_t kVersion = 1;
constexpr std::uint8_t kHasPrevious = 1;
constexpr std::uint8_t kHasNext = 2;

void writeFloat(ByteWriter& w, float v)
{
	w.u32(std::bit_cast<std::uint32_t>(v));
}

bool readFloat(ByteReader& r, float& v)
{
	std::uint32_t raw = 0;
	if (!r.u32(raw)) {
		return false;
	}
	v = std::bit_cast<float>(raw);
	return true;
}

void writeFloat3(ByteWriter& w, Float3 v)
{
	writeFloat(w, v.x);
	writeFloat(w, v.y);
	writeFloat(w, v.z);
}

bool readFloat3(ByteReader& r, Float3& v)
{
	return readFloat(r, v.x) && readFloat(r, v.y) && readFloat(r, v.z);
}

void writeMatrix(ByteWriter& w, const Float4x4& m)
{
	for (const Float4& c : m.columns) {
		writeFloat(w, c.x);
		writeFloat(w, c.y);
		writeFloat(w, c.z);
		writeFloat(w, c.w);
	}
}

bool readMatrix(ByteReader& r, Float4x4& m)
{
	for (Float4& c : m.columns) {
		if (!readFloat(r, c.x) || !readFloat(r, c.y) || !readFloat(r, c.z) || !readFloat(r, c.w)) {
			return false;
		}
	}
	return true;
}

Error malformed()
{
	return Error::make(ErrorCode::Codec, "The bytes are not a scene");
}

}  // namespace

float SceneCamera::verticalFieldOfView() const noexcept
{
	if (focalLength <= 0 || sensorHeight <= 0) {
		return 0;
	}
	return static_cast<float>(2.0 * std::atan(0.5 * static_cast<double>(sensorHeight) / static_cast<double>(focalLength)));
}

Float4x4 SceneCamera::projection(float aspect) const noexcept
{
	const double halfAngle = 0.5 * static_cast<double>(verticalFieldOfView());
	if (halfAngle <= 0 || aspect <= 0 || nearPlane <= 0 || farPlane <= nearPlane) {
		return {};
	}
	const double f = 1.0 / std::tan(halfAngle);
	const double n = nearPlane;
	const double fa = farPlane;
	Float4x4 m;
	m.columns[0] = {static_cast<float>(f / aspect), 0, 0, 0};
	m.columns[1] = {0, static_cast<float>(f), 0, 0};
	m.columns[2] = {0, 0, static_cast<float>(fa / (n - fa)), -1};
	m.columns[3] = {0, 0, static_cast<float>(n * fa / (n - fa)), 0};
	return m;
}

std::optional<CameraRays> cameraRays(const SceneCamera& camera, float aspect) noexcept
{
	const Float4x4 projection = camera.projection(aspect);
	if (projection == Float4x4{}) {
		return std::nullopt;
	}
	const auto turned = [&](const Float4& direction) { return (camera.cameraToWorld * direction).xyz(); };
	return CameraRays{camera.cameraToWorld.translationPart(), turned({1.0f / projection.columns[0].x, 0, 0, 0}), turned({0, 1.0f / projection.columns[1].y, 0, 0}), turned({0, 0, -1.0f, 0})};
}

Float4x4 SceneCamera::lookAt(Float3 position, Float3 target, float roll) noexcept
{
	Float3 back = position - target;
	if (length(back) <= 1e-12f) {
		back = {0, 0, 1};
	}
	back = normalize(back);
	Float3 up{0, 1, 0};
	if (length(cross(up, back)) <= 1e-6f) {
		up = {0, 0, -1};
	}
	Float3 right = normalize(cross(up, back));
	Float3 trueUp = cross(back, right);
	if (roll != 0) {
		const Quat turn = Quat::fromAxisAngle(back, roll);
		right = turn.act(right);
		trueUp = turn.act(trueUp);
	}
	Float4x4 m;
	m.columns[0] = {right.x, right.y, right.z, 0};
	m.columns[1] = {trueUp.x, trueUp.y, trueUp.z, 0};
	m.columns[2] = {back.x, back.y, back.z, 0};
	m.columns[3] = {position.x, position.y, position.z, 1};
	return m;
}

CameraMotion SceneSnapshot::cameraMotion() const noexcept
{
	if (previousCamera && nextCamera) {
		return cameraMotionCentral(*previousCamera, *nextCamera, frameDuration);
	}
	if (nextCamera) {
		return cameraMotionForward(camera.cameraToWorld, *nextCamera, frameDuration);
	}
	if (previousCamera) {
		return cameraMotionBackward(*previousCamera, camera.cameraToWorld, frameDuration);
	}
	return {};
}

float SceneSnapshot::focusDistance() const noexcept
{
	return ofxgrip::focusDistance(camera.cameraToWorld.translationPart(), layerTransform.translationPart());
}

Bytes SceneSnapshot::encode() const
{
	Bytes out;
	ByteWriter w(out);
	w.raw(kMagic);
	w.u32(kVersion);
	writeMatrix(w, camera.cameraToWorld);
	writeFloat(w, camera.focalLength);
	writeFloat(w, camera.sensorHeight);
	writeFloat(w, camera.nearPlane);
	writeFloat(w, camera.farPlane);
	w.u8(static_cast<std::uint8_t>((previousCamera ? kHasPrevious : 0) | (nextCamera ? kHasNext : 0)));
	if (previousCamera) {
		writeMatrix(w, *previousCamera);
	}
	if (nextCamera) {
		writeMatrix(w, *nextCamera);
	}
	writeFloat(w, frameDuration);
	writeMatrix(w, layerTransform);
	w.u32(static_cast<std::uint32_t>(lights.size()));
	for (const SceneLight& light : lights) {
		w.u8(static_cast<std::uint8_t>(light.kind));
		w.f64(light.color.r);
		w.f64(light.color.g);
		w.f64(light.color.b);
		writeFloat(w, light.intensity);
		writeFloat3(w, light.position);
		writeFloat3(w, light.direction);
		writeFloat(w, light.coneAngle);
		writeFloat(w, light.falloffAngle);
	}
	return out;
}

Error SceneSnapshot::decode(std::span<const std::uint8_t> bytes, SceneSnapshot& out)
{
	out = {};
	ByteReader r(bytes);
	std::uint32_t version = 0;
	if (!r.magic(kMagic) || !r.u32(version)) {
		return malformed();
	}
	if (version != kVersion) {
		return Error::make(ErrorCode::Codec, "The scene has a version this build does not read").with("version", std::to_string(version));
	}
	SceneSnapshot value;
	std::uint8_t samples = 0;
	if (!readMatrix(r, value.camera.cameraToWorld) || !readFloat(r, value.camera.focalLength) || !readFloat(r, value.camera.sensorHeight) ||
	    !readFloat(r, value.camera.nearPlane) || !readFloat(r, value.camera.farPlane) || !r.u8(samples)) {
		return malformed();
	}
	if ((samples & ~(kHasPrevious | kHasNext)) != 0) {
		return malformed();
	}
	if ((samples & kHasPrevious) != 0) {
		Float4x4 m;
		if (!readMatrix(r, m)) {
			return malformed();
		}
		value.previousCamera = m;
	}
	if ((samples & kHasNext) != 0) {
		Float4x4 m;
		if (!readMatrix(r, m)) {
			return malformed();
		}
		value.nextCamera = m;
	}
	std::uint32_t count = 0;
	if (!readFloat(r, value.frameDuration) || !readMatrix(r, value.layerTransform) || !r.u32(count) || count > kMaximumLights) {
		return malformed();
	}
	for (std::uint32_t i = 0; i < count; ++i) {
		SceneLight light;
		std::uint8_t kind = 0;
		if (!r.u8(kind) || kind > static_cast<std::uint8_t>(LightKind::Spot)) {
			return malformed();
		}
		light.kind = static_cast<LightKind>(kind);
		if (!r.f64(light.color.r) || !r.f64(light.color.g) || !r.f64(light.color.b) || !readFloat(r, light.intensity) ||
		    !readFloat3(r, light.position) || !readFloat3(r, light.direction) || !readFloat(r, light.coneAngle) ||
		    !readFloat(r, light.falloffAngle)) {
			return malformed();
		}
		value.lights.push_back(light);
	}
	if (!r.done()) {
		return malformed();
	}
	out = std::move(value);
	return Error::none();
}

OFXGRIP_NAMESPACE_END
