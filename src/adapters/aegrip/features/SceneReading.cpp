// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/features/SceneReading.hpp>

#include <algorithm>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

using Form = SceneParameter::Form;

constexpr double kFarthestPlace = 1000000;

class ParameterList {
public:
	void group(std::string key, std::string label) { out_.push_back({Form::Group, std::move(key), std::move(label), 0, 0, 0, 0, 0, {}, {}}); }
	SceneParameter& add(Form form, std::string_view field, std::string label, double value, double minimum, double maximum, double shownMinimum, double shownMaximum)
	{
		return out_.emplace_back(SceneParameter{form, sceneParameterKey(field, light), std::move(label), value, minimum, maximum, shownMinimum, shownMaximum, {}, rule});
	}
	void place(std::string_view field, const std::string& label, const Point3D& start)
	{
		for (const auto& [axis, value] : {std::pair{"X", start.x}, std::pair{"Y", start.y}, std::pair{"Z", start.z}}) {
			add(Form::Number, std::string(field) + axis, label + " " + axis, value, -kFarthestPlace, kFarthestPlace, -5, 5);
		}
	}
	std::vector<SceneParameter> take() { return std::move(out_); }

	unsigned light{0};
	std::string rule;

private:
	std::vector<SceneParameter> out_;
};

void addLight(ParameterList& list, unsigned n)
{
	const std::string number = std::to_string(n);
	const std::string kind = sceneParameterKey("kind", n);
	list.light = n;
	list.group("light" + number, "Light " + number);
	list.rule.clear();
	list.add(Form::Menu, "kind", "Kind", 0, 0, 0, 0, 0);
	list.rule = kind + " != 'off'";
	list.add(Form::Color, "color", "Color", 1, 0, 1, 0, 1);
	list.add(Form::Number, "intensity", "Intensity", 1, 0, 1000, 0, 4);
	list.rule = kind + " in ('directional', 'point', 'spot')";
	list.place("position", "Position", {0, 0, 1});
	list.place("target", "Target", {0, 0, 0});
	list.rule = kind + " == 'spot'";
	list.add(Form::Number, "cone", "Cone Angle", 45, 0, 180, 0, 180);
	list.add(Form::Number, "falloff", "Falloff Angle", 0, 0, 180, 0, 90);
}

}  // namespace

std::vector<SceneParameter> sceneParameters(unsigned lightCount)
{
	ParameterList list;
	list.group("camera", "Camera");
	list.place("position", "Position", kSceneCameraPosition);
	list.place("target", "Target", {0, 0, 0});
	list.add(Form::Angle, "roll", "Roll", 0, 0, 0, 0, 0);
	list.add(Form::Number, "focalLength", "Focal Length", kSceneFocalLength, 1, 2000, 10, 300).hint = "The focal length in millimeters on a sensor 24 mm high.";
	list.add(Form::Number, "near", "Near Plane", 0.01, 0.0001, kFarthestPlace, 0.001, 10);
	list.add(Form::Number, "far", "Far Plane", 1000, 0.001, kFarthestPlace, 10, 10000);
	for (unsigned n = 1; n <= std::min(lightCount, kMaximumSceneLightParameters); ++n) {
		addLight(list, n);
	}
	return list.take();
}

OFXGRIP_AEGRIP_NAMESPACE_END
