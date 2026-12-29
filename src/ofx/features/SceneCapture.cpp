// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/features/SceneCapture.hpp>

#include <ofxgrip/ofx/features/SceneReading.hpp>

#include "../effect/InstanceActions.hpp"

#include <ofxgrip/ofx/effect/EffectDescriptor.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <algorithm>
#include <cctype>
#include <numbers>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

namespace {

std::vector<VisibilityRule> lightRules(unsigned lightCount)
{
	std::vector<VisibilityRule> rules;
	for (unsigned n = 1; n <= lightCount; ++n) {
		const auto key = [n](std::string_view field) { return sceneParameterKey(field, n); };
		const std::string lit = key("kind") + " != 'Off'";
		const std::string placed = key("kind") + " in ('Directional', 'Point', 'Spot')";
		const std::string spot = key("kind") + " == 'Spot'";
		rules.insert(rules.end(), {{key("color"), lit, ""}, {key("intensity"), lit, ""}, {key("position"), placed, ""}, {key("target"), placed, ""}, {key("cone"), spot, ""}, {key("falloff"), spot, ""}});
	}
	return rules;
}

Float3 toFloat3(const Point3D& p)
{
	return {static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)};
}

// Reads one parameter at a time. A name the effect lacks, or a value of another kind, leaves `out`
// unchanged.
class Reader {
public:
	Reader(const SceneSource& source, Time time) : source_(source), time_(time) {}

	bool has(const std::string& key) const { return source_.has(key); }

	template <typename T>
	Error read(const std::string& key, T& out)
	{
		if (!has(key)) {
			return Error::none();
		}
		Value value;
		if (Error e = source_.read(key, time_, value)) {
			return e;
		}
		if (const T* v = value.tryAs<T>()) {
			out = *v;
		}
		return Error::none();
	}

	Error number(const std::string& key, float& out)
	{
		double v = out;
		if (Error e = read(key, v)) {
			return e;
		}
		out = static_cast<float>(v);
		return Error::none();
	}

private:
	const SceneSource& source_;
	Time time_;
};

Error readCamera(Reader& reader, Float4x4& transform, SceneCamera* camera)
{
	Point3D position = kSceneCameraPosition;
	Point3D target;
	double roll = 0;
	if (Error e = reader.read(sceneParameterKey("position"), position)) {
		return e;
	}
	if (Error e = reader.read(sceneParameterKey("target"), target)) {
		return e;
	}
	if (Error e = reader.read(sceneParameterKey("roll"), roll)) {
		return e;
	}
	transform = SceneCamera::lookAt(toFloat3(position), toFloat3(target), static_cast<float>(roll * std::numbers::pi / 180.0));
	if (camera == nullptr) {
		return Error::none();
	}
	if (Error e = reader.number(sceneParameterKey("focalLength"), camera->focalLength)) {
		return e;
	}
	if (Error e = reader.number(sceneParameterKey("near"), camera->nearPlane)) {
		return e;
	}
	return reader.number(sceneParameterKey("far"), camera->farPlane);
}

Error readLight(Reader& reader, unsigned n, std::vector<SceneLight>& lights)
{
	int kind = 0;
	if (Error e = reader.read(sceneParameterKey("kind", n), kind)) {
		return e;
	}
	if (kind <= 0 || kind > static_cast<int>(LightKind::Spot) + 1) {
		return Error::none();
	}
	SceneLight light;
	light.kind = static_cast<LightKind>(kind - 1);
	Point3D position{light.position.x, light.position.y, light.position.z};
	Point3D target{0, 0, -1};
	if (Error e = reader.read(sceneParameterKey("color", n), light.color)) {
		return e;
	}
	if (Error e = reader.number(sceneParameterKey("intensity", n), light.intensity)) {
		return e;
	}
	if (Error e = reader.read(sceneParameterKey("position", n), position)) {
		return e;
	}
	if (Error e = reader.read(sceneParameterKey("target", n), target)) {
		return e;
	}
	if (Error e = reader.number(sceneParameterKey("cone", n), light.coneAngle)) {
		return e;
	}
	if (Error e = reader.number(sceneParameterKey("falloff", n), light.falloffAngle)) {
		return e;
	}
	light.position = toFloat3(position);
	const Float3 toward = toFloat3(target) - light.position;
	light.direction = length(toward) > 1e-12f ? normalize(toward) : Float3{0, 0, -1};
	lights.push_back(light);
	return Error::none();
}

}  // namespace

SceneCapture::SceneCapture(SceneCaptureOptions options)
: options_{options.camera, std::min(options.lights, kMaximumSceneLightParameters)}, visibility_(lightRules(options_.lights))
{
}

void SceneCapture::describe(ContextDescriptor& context)
{
	ParamSetDescriptor& params = context.params();
	const auto angle = [&params](std::string name, double value) { return params.addDouble(std::move(name)).defaultValue(value).range(-360, 360).doubleType(DoubleType::Angle); };

	if (options_.camera) {
		const auto camera = [](std::string_view field) { return sceneParameterKey(field); };
		const GroupParam cameraGroup = params.addGroup("camera").label("Camera");
		params.addDouble3D(camera("position")).label("Position").defaultValue(kSceneCameraPosition).parent(cameraGroup);
		params.addDouble3D(camera("target")).label("Target").defaultValue({0, 0, 0}).parent(cameraGroup);
		angle(camera("roll"), 0).label("Roll").parent(cameraGroup);
		params.addDouble(camera("focalLength")).label("Focal Length").hint("The focal length in millimeters on a 24 mm sensor height.").defaultValue(kSceneFocalLength).range(1, 2000).displayRange(10, 300).parent(cameraGroup);
		params.addDouble(camera("near")).label("Near Plane").defaultValue(0.01).range(0.0001, 1e6).displayRange(0.001, 10).parent(cameraGroup);
		params.addDouble(camera("far")).label("Far Plane").defaultValue(1000).range(0.001, 1e9).displayRange(10, 10000).parent(cameraGroup);
	}

	for (unsigned n = 1; n <= options_.lights; ++n) {
		const auto key = [n](std::string_view field) { return sceneParameterKey(field, n); };
		const GroupParam group = params.addGroup("light" + std::to_string(n)).label("Light " + std::to_string(n));
		params.addChoice(key("kind")).label("Kind").option("Off").option("Ambient").option("Directional").option("Point").option("Spot").defaultIndex(0).parent(group);
		params.addRGB(key("color")).label("Color").defaultValue({1, 1, 1}).parent(group);
		params.addDouble(key("intensity")).label("Intensity").defaultValue(1).range(0, 1000).displayRange(0, 4).parent(group);
		params.addDouble3D(key("position")).label("Position").defaultValue({0, 0, 1}).parent(group);
		params.addDouble3D(key("target")).label("Target").defaultValue({0, 0, 0}).parent(group);
		angle(key("cone"), 45).label("Cone Angle").parent(group);
		angle(key("falloff"), 0).label("Falloff Angle").parent(group);
	}
}

void SceneCapture::buildSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder)
{
	const RenderInfo& info = builder.info();
	SceneSnapshot scene;
	const ParamAccess& params = InstanceActions::paramAccess(effect);
	const SceneSource source{[&](const std::string& name) { return params.has(name); }, [&](const std::string& name, Time time, Value& out) { return params.read(name, time, out); }};
	if (Error e = captureScene(source, info.time, info.frameRate, scene)) {
		effect.host().log().warning("The scene parameters could not be read: " + e.describe());
		return;
	}
	builder.setExtra(std::string(kSnapshotKey), scene.encode());
}

std::string sceneParameterKey(std::string_view field, unsigned light)
{
	std::string key = light == 0 ? std::string("camera") : "light" + std::to_string(light);
	if (!field.empty()) {
		key += static_cast<char>(std::toupper(static_cast<unsigned char>(field.front())));
		key.append(field.substr(1));
	}
	return key;
}

Error captureScene(const SceneSource& source, Time time, double frameRate, SceneSnapshot& out)
{
	SceneSnapshot scene;
	if (frameRate > 0) {
		scene.frameDuration = static_cast<float>(1.0 / frameRate);
	}
	Reader now(source, time);
	if (Error e = readCamera(now, scene.camera.cameraToWorld, &scene.camera)) {
		return e;
	}
	if (now.has(sceneParameterKey("position"))) {
		Float4x4 previous;
		Float4x4 next;
		Reader before(source, time - 1);
		Reader after(source, time + 1);
		if (Error e = readCamera(before, previous, nullptr)) {
			return e;
		}
		if (Error e = readCamera(after, next, nullptr)) {
			return e;
		}
		scene.previousCamera = previous;
		scene.nextCamera = next;
	}
	for (unsigned n = 1; n <= kMaximumSceneLightParameters; ++n) {
		if (!now.has(sceneParameterKey("kind", n))) {
			break;
		}
		if (Error e = readLight(now, n, scene.lights)) {
			return e;
		}
	}
	out = std::move(scene);
	return Error::none();
}

std::optional<SceneSnapshot> sceneFrom(const RenderSnapshot& snapshot)
{
	const Bytes* bytes = snapshot.extra(SceneCapture::kSnapshotKey);
	if (bytes == nullptr) {
		return std::nullopt;
	}
	SceneSnapshot scene;
	if (SceneSnapshot::decode(*bytes, scene)) {
		return std::nullopt;
	}
	return scene;
}

OFXGRIP_NAMESPACE_END
