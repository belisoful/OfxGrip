// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/SceneExtension.hpp>

#include <ofxgrip/core/Events.hpp>
#include <ofxgrip/core/HostServices.hpp>
#include <ofxgrip/core/RenderSnapshot.hpp>

#include <algorithm>
#include <cctype>
#include <numbers>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr double kDefaultFocalLength = 50.0;
constexpr double kSensorHeight = 24.0;

const std::vector<ChoiceOption>& lightKinds()
{
	static const std::vector<ChoiceOption> kinds{
		{"off", "Off"}, {"ambient", "Ambient"}, {"directional", "Directional"}, {"point", "Point"}, {"spot", "Spot"},
	};
	return kinds;
}

ParameterSpec point3D(ParameterId id, std::string key, std::string label, Point3D value)
{
	ParameterSpec spec;
	spec.id = id;
	spec.key = std::move(key);
	spec.type = ParameterType::Point3D;
	spec.label = std::move(label);
	spec.defaultValue = value;
	return spec;
}

Float3 toFloat3(const Point3D& p)
{
	return {static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)};
}

// Reads one parameter by key at a time. A key the manifest lacks, or a value of another kind,
// leaves `out` unchanged.
class Reader {
public:
	Reader(ParameterService& parameters, Time time) : parameters_(parameters), time_(time) {}

	bool has(const std::string& key) const { return parameters_.idForKey(key) != kParameterIdNone; }

	template <typename T>
	Error read(const std::string& key, T& out)
	{
		const ParameterId id = parameters_.idForKey(key);
		if (id == kParameterIdNone) {
			return Error::none();
		}
		Value value;
		if (Error e = parameters_.get(id, time_, value)) {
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
	ParameterService& parameters_;
	Time time_;
};

Error readCamera(Reader& reader, Float4x4& transform, SceneCamera* camera)
{
	Point3D position{0, 0, kDefaultFocalLength / kSensorHeight};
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

std::string sceneParameterKey(std::string_view field, unsigned light)
{
	std::string key = light == 0 ? std::string("camera") : "light" + std::to_string(light);
	if (!field.empty()) {
		key += static_cast<char>(std::toupper(static_cast<unsigned char>(field.front())));
		key.append(field.substr(1));
	}
	return key;
}

ParameterId addSceneParameters(EffectManifest& manifest, ParameterId firstId, unsigned lightCount)
{
	lightCount = std::min(lightCount, kMaximumSceneLightParameters);
	ParameterId id = firstId;
	const auto key = [](std::string_view field, unsigned light = 0) { return sceneParameterKey(field, light); };

	ParameterSpec camera = ParameterSpec::groupParam(id++, "camera", "Camera");
	camera.children.push_back(point3D(id++, key("position"), "Position", {0, 0, kDefaultFocalLength / kSensorHeight}));
	camera.children.push_back(point3D(id++, key("target"), "Target", {0, 0, 0}));
	camera.children.push_back(ParameterSpec::angleParam(id++, key("roll"), "Roll", 0));
	camera.children.push_back(ParameterSpec::floatParam(id++, key("focalLength"), "Focal Length", kDefaultFocalLength, 1, 2000)
	                              .withDisplayRange(10, 300)
	                              .withHint("The focal length in millimeters on a 24 mm sensor height."));
	camera.children.push_back(ParameterSpec::floatParam(id++, key("near"), "Near Plane", 0.01, 0.0001, 1e6).withDisplayRange(0.001, 10));
	camera.children.push_back(ParameterSpec::floatParam(id++, key("far"), "Far Plane", 1000, 0.001, 1e9).withDisplayRange(10, 10000));
	manifest.parameters.push_back(std::move(camera));

	for (unsigned n = 1; n <= lightCount; ++n) {
		const std::string kind = key("kind", n);
		const std::string lit = kind + " != 'off'";
		const std::string placed = kind + " in ('directional', 'point', 'spot')";
		const std::string spot = kind + " == 'spot'";
		ParameterSpec group = ParameterSpec::groupParam(id++, "light" + std::to_string(n), "Light " + std::to_string(n));
		group.children.push_back(ParameterSpec::menuParam(id++, kind, "Kind", lightKinds(), 0));
		group.children.push_back(ParameterSpec::rgbParam(id++, key("color", n), "Color", {1, 1, 1}).withVisibleWhen(lit));
		group.children.push_back(ParameterSpec::floatParam(id++, key("intensity", n), "Intensity", 1, 0, 1000).withDisplayRange(0, 4).withVisibleWhen(lit));
		group.children.push_back(point3D(id++, key("position", n), "Position", {0, 0, 1}).withVisibleWhen(placed));
		group.children.push_back(point3D(id++, key("target", n), "Target", {0, 0, 0}).withVisibleWhen(placed));
		group.children.push_back(ParameterSpec::angleParam(id++, key("cone", n), "Cone Angle", 45).withVisibleWhen(spot));
		group.children.push_back(ParameterSpec::angleParam(id++, key("falloff", n), "Falloff Angle", 0).withVisibleWhen(spot));
		manifest.parameters.push_back(std::move(group));
	}
	manifest.properties["scene"] = Value(true);
	return id;
}

Error captureScene(ParameterService& parameters, Time time, double frameRate, SceneSnapshot& out)
{
	SceneSnapshot scene;
	if (frameRate > 0) {
		scene.frameDuration = static_cast<float>(1.0 / frameRate);
	}
	Reader now(parameters, time);
	if (Error e = readCamera(now, scene.camera.cameraToWorld, &scene.camera)) {
		return e;
	}
	if (now.has(sceneParameterKey("position"))) {
		Float4x4 previous;
		Float4x4 next;
		Reader before(parameters, time - 1);
		Reader after(parameters, time + 1);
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
	const Bytes* bytes = snapshot.extra(SceneExtension::kSnapshotKey);
	if (bytes == nullptr) {
		return std::nullopt;
	}
	SceneSnapshot scene;
	if (SceneSnapshot::decode(*bytes, scene)) {
		return std::nullopt;
	}
	return scene;
}

void SceneExtension::handle(Event& event)
{
	if (event.id != EventId::BuildSnapshot) {
		return;
	}
	auto& snapshot = static_cast<SnapshotEvent&>(event);
	const RenderInfo& info = snapshot.builder.info();
	SceneSnapshot scene;
	if (Error e = captureScene(host()->services().parameters(), info.time, info.frameRate, scene)) {
		host()->services().log().warning("The scene parameters could not be read: " + e.describe());
		return;
	}
	snapshot.builder.setExtra(std::string(kSnapshotKey), scene.encode());
}

OFXGRIP_NAMESPACE_END
