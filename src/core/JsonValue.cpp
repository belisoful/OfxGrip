// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "JsonValue.hpp"

#include <array>
#include <initializer_list>
#include <vector>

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
		out = Value::whole(j.get<double>());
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
		// The members in the order given, or nothing when one is missing or is no number.
		const auto numbers = [&j](std::initializer_list<const char*> keys) {
			std::vector<double> found;
			for (const char* key : keys) {
				const auto it = j.find(key);
				if (it == j.end() || !it->is_number()) {
					return std::vector<double>();
				}
				found.push_back(it->get<double>());
			}
			return found;
		};
		for (const auto& [red, green, blue, alpha] : {std::array{"red", "green", "blue", "alpha"}, std::array{"r", "g", "b", "a"}}) {
			if (!j.contains(red) || !j.contains(green) || !j.contains(blue)) {
				continue;
			}
			if (j.contains(alpha)) {
				const std::vector<double> c = numbers({red, green, blue, alpha});
				out = c.empty() ? Value() : Value(RGBA{c[0], c[1], c[2], c[3]});
				return !c.empty();
			}
			const std::vector<double> c = numbers({red, green, blue});
			out = c.empty() ? Value() : Value(RGB{c[0], c[1], c[2]});
			return !c.empty();
		}
		if (j.contains("x") && j.contains("y")) {
			if (j.contains("z")) {
				const std::vector<double> p = numbers({"x", "y", "z"});
				out = p.empty() ? Value() : Value(Point3D{p[0], p[1], p[2]});
				return !p.empty();
			}
			const std::vector<double> p = numbers({"x", "y"});
			out = p.empty() ? Value() : Value(Point2D{p[0], p[1]});
			return !p.empty();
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
