// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "JsonValue.hpp"

OFXGRIP_NAMESPACE_BEGIN

namespace json {

using Json = nlohmann::json;

Error fail(const std::string& path, const std::string& why)
{
	return Error::make(ErrorCode::InvalidManifest, "Manifest JSON is invalid", why).with("path", path);
}

bool readValue(const Json& j, Value& out)
{
	if (j.is_null()) {
		out = Value();
		return true;
	}
	if (j.is_boolean()) {
		out = Value(j.get<bool>());
		return true;
	}
	if (j.is_number_integer()) {
		out = Value(j.get<int>());
		return true;
	}
	if (j.is_number_float()) {
		out = Value(j.get<double>());
		return true;
	}
	if (j.is_string()) {
		out = Value(j.get<std::string>());
		return true;
	}
	if (j.is_array() && !j.empty()) {
		for (const auto& e : j) {
			if (!e.is_number()) {
				return false;
			}
		}
		if (j.size() == 2) {
			out = Value(Point2D{j[0].get<double>(), j[1].get<double>()});
			return true;
		}
		if (j.size() == 3) {
			out = Value(Point3D{j[0].get<double>(), j[1].get<double>(), j[2].get<double>()});
			return true;
		}
		if (j.size() == 4) {
			out = Value(RGBA{j[0].get<double>(), j[1].get<double>(), j[2].get<double>(), j[3].get<double>()});
			return true;
		}
		return false;
	}
	if (j.is_object()) {
		if (j.contains("red") && j.contains("green") && j.contains("blue")) {
			if (j.contains("alpha")) {
				out = Value(RGBA{j["red"].get<double>(), j["green"].get<double>(), j["blue"].get<double>(), j["alpha"].get<double>()});
			} else {
				out = Value(RGB{j["red"].get<double>(), j["green"].get<double>(), j["blue"].get<double>()});
			}
			return true;
		}
		if (j.contains("r") && j.contains("g") && j.contains("b")) {
			if (j.contains("a")) {
				out = Value(RGBA{j["r"].get<double>(), j["g"].get<double>(), j["b"].get<double>(), j["a"].get<double>()});
			} else {
				out = Value(RGB{j["r"].get<double>(), j["g"].get<double>(), j["b"].get<double>()});
			}
			return true;
		}
		if (j.contains("x") && j.contains("y")) {
			if (j.contains("z")) {
				out = Value(Point3D{j["x"].get<double>(), j["y"].get<double>(), j["z"].get<double>()});
			} else {
				out = Value(Point2D{j["x"].get<double>(), j["y"].get<double>()});
			}
			return true;
		}
	}
	return false;
}

bool readDoubles(const Json& j, std::vector<double>& out)
{
	out.clear();
	if (j.is_number()) {
		out.push_back(j.get<double>());
		return true;
	}
	if (j.is_array()) {
		for (const auto& e : j) {
			if (!e.is_number()) {
				return false;
			}
			out.push_back(e.get<double>());
		}
		return true;
	}
	return false;
}

}  // namespace json

OFXGRIP_NAMESPACE_END
