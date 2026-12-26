// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The manifest records of the parameters that the native features declare for themselves on a native
// effect.
#include <ofxgrip/adapters/fxgrip/About.hpp>
#include <ofxgrip/adapters/fxgrip/Debug.hpp>
#include <ofxgrip/adapters/fxgrip/Licensing.hpp>
#include <ofxgrip/adapters/fxgrip/SceneExtension.hpp>

#include <ofxgrip/ofx/features/SceneReading.hpp>

#include <algorithm>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

ParameterSpec menuRecord(ParameterId id, std::string key, std::string label, std::vector<ChoiceOption> rows)
{
	ParameterSpec spec = ParameterSpec::menuParam(id, std::move(key), std::move(label), std::move(rows), 0);
	spec.hostFlags = HostFlag::NotAnimatable | HostFlag::NoEvaluateOnChange | HostFlag::NoUndo | HostFlag::DontSave;
	spec.appFlags = AppFlag::NoState | AppFlag::PresetNoValue | AppFlag::PresetNoTags | AppFlag::PresetNoMeta;
	return spec;
}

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

}  // namespace

ParameterSpec aboutMenuParameter(const AboutMenu& menu, ParameterId id, std::string key)
{
	return menuRecord(id, std::move(key), About::label(menu), About::rows(menu));
}

ParameterSpec debugMenuParameter(ParameterId id, std::string key, bool licensing)
{
	ParameterSpec spec = menuRecord(id, std::move(key), "Debug", Debug::rows(licensing));
	spec.appFlags |= AppFlag::NoDebug;
	return spec;
}

ParameterId addSceneParameters(EffectManifest& manifest, ParameterId firstId, unsigned lightCount)
{
	lightCount = std::min(lightCount, kMaximumSceneLightParameters);
	ParameterId id = firstId;
	const auto key = [](std::string_view field, unsigned light = 0) { return sceneParameterKey(field, light); };

	ParameterSpec camera = ParameterSpec::groupParam(id++, "camera", "Camera");
	camera.children.push_back(point3D(id++, key("position"), "Position", kSceneCameraPosition));
	camera.children.push_back(point3D(id++, key("target"), "Target", {0, 0, 0}));
	camera.children.push_back(ParameterSpec::angleParam(id++, key("roll"), "Roll", 0));
	camera.children.push_back(ParameterSpec::floatParam(id++, key("focalLength"), "Focal Length", kSceneFocalLength, 1, 2000)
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

ParameterSpec licenseStatusParameter(ParameterId id, std::string key)
{
	ParameterSpec spec = ParameterSpec::boolParam(id, std::move(key), "Product Licensed", false);
	spec.hostFlags = HostFlag::Hidden | HostFlag::NotAnimatable | HostFlag::NoEvaluateOnChange | HostFlag::NoUndo | HostFlag::DontSave;
	spec.appFlags = AppFlag::NoState | AppFlag::PresetNoValue | AppFlag::PresetNoTags | AppFlag::PresetNoMeta;
	return spec;
}

ParameterSpec licensingMenuParameter(const LicensingSpec& spec, const LicensingProvider* provider, ParameterId id, std::string key)
{
	return menuRecord(id, std::move(key), "Licensing", Licensing::rows(spec, provider));
}

OFXGRIP_FXGRIP_NAMESPACE_END
