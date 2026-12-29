// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/ManifestJson.hpp>

#include "../../core/JsonValue.hpp"

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

using Json = nlohmann::json;
using json::fail;
using json::readDoubles;
using json::readValue;

Json writeValue(const Value& v)
{
	switch (v.kind()) {
	case ValueKind::Empty:
		return nullptr;
	case ValueKind::Bool:
		return v.as<bool>();
	case ValueKind::Int:
		return v.as<int>();
	case ValueKind::Double:
		return v.as<double>();
	case ValueKind::Point2D:
		return Json{{"x", v.as<Point2D>().x}, {"y", v.as<Point2D>().y}};
	case ValueKind::Point3D:
		return Json{{"x", v.as<Point3D>().x}, {"y", v.as<Point3D>().y}, {"z", v.as<Point3D>().z}};
	case ValueKind::RGB:
		return Json{{"r", v.as<RGB>().r}, {"g", v.as<RGB>().g}, {"b", v.as<RGB>().b}};
	case ValueKind::RGBA:
		return Json{{"r", v.as<RGBA>().r}, {"g", v.as<RGBA>().g}, {"b", v.as<RGBA>().b}, {"a", v.as<RGBA>().a}};
	case ValueKind::String:
		return v.as<std::string>();
	case ValueKind::Blob:
		return Json::binary(v.as<Bytes>());
	}
	return nullptr;
}

/*! The library throws for a member of another type. */
Error wrongType(const std::string& path, const Json::exception& problem)
{
	return fail(path, problem.what());
}

Error readMembers(const Json& j, const std::string& path, ParameterSpec& out);

Error readParameter(const Json& j, const std::string& path, ParameterSpec& out)
{
	try {
		return readMembers(j, path, out);
	} catch (const Json::exception& problem) {
		return wrongType(path, problem);
	}
}

Error readParameters(const Json& j, const std::string& path, std::vector<ParameterSpec>& out)
{
	if (!j.is_array()) {
		return fail(path, "expected an array");
	}
	std::size_t index = 0;
	for (const auto& item : j) {
		ParameterSpec spec;
		if (Error e = readParameter(item, path + "[" + std::to_string(index) + "]", spec)) {
			return e;
		}
		out.push_back(std::move(spec));
		++index;
	}
	return Error::none();
}

Error readMembers(const Json& j, const std::string& path, ParameterSpec& out)
{
	if (!j.is_object()) {
		return fail(path, "expected an object");
	}
	if (j.contains("id")) {
		if (!j["id"].is_number_unsigned()) {
			return fail(path + ".id", "expected an unsigned integer");
		}
		out.id = j["id"].get<ParameterId>();
	}
	if (j.contains("key")) {
		out.key = j["key"].get<std::string>();
	}
	if (j.contains("type")) {
		if (!j["type"].is_string() || !parseParameterType(j["type"].get<std::string>(), out.type)) {
			return fail(path + ".type", "unknown parameter type");
		}
	}
	if (j.contains("label")) {
		out.label = j["label"].get<std::string>();
	} else if (j.contains("name")) {
		out.label = j["name"].get<std::string>();
	}
	if (j.contains("hint")) {
		out.hint = j["hint"].get<std::string>();
	} else if (j.contains("description")) {
		out.hint = j["description"].get<std::string>();
	}
	if (j.contains("parent")) {
		out.parent = j["parent"].get<ParameterId>();
	} else if (j.contains("parentid")) {
		out.parent = j["parentid"].get<ParameterId>();
	}
	if (j.contains("default") && !readValue(j["default"], out.defaultValue)) {
		return fail(path + ".default", "unreadable value");
	}
	if (!j.contains("default") && out.type == ParameterType::Point && j.contains("x") && j.contains("y")) {
		if (!j["x"].is_number() || !j["y"].is_number()) {
			return fail(path, "expected numbers for x and y");
		}
		out.defaultValue = Value(Point2D{j["x"].get<double>(), j["y"].get<double>()});
		out.fractionalDefault = true;
	}
	if (j.contains("resetvalue") && !readValue(j["resetvalue"], out.resetValue)) {
		return fail(path + ".resetvalue", "unreadable value");
	}
	if (j.contains("range")) {
		const auto& r = j["range"];
		if (!r.is_array() || r.size() != 2) {
			return fail(path + ".range", "expected [min, max]");
		}
		if (!readDoubles(r[0], out.minimum) || !readDoubles(r[1], out.maximum)) {
			return fail(path + ".range", "expected numbers");
		}
	}
	if (j.contains("minimum") && !readDoubles(j["minimum"], out.minimum)) {
		return fail(path + ".minimum", "expected a number or array");
	}
	if (j.contains("maximum") && !readDoubles(j["maximum"], out.maximum)) {
		return fail(path + ".maximum", "expected a number or array");
	}
	if (j.contains("displayRange")) {
		const auto& r = j["displayRange"];
		if (!r.is_array() || r.size() != 2 || !readDoubles(r[0], out.displayMinimum) || !readDoubles(r[1], out.displayMaximum)) {
			return fail(path + ".displayRange", "expected [min, max]");
		}
	}
	if (j.contains("slidermin") && !readDoubles(j["slidermin"], out.displayMinimum)) {
		return fail(path + ".slidermin", "expected a number");
	}
	if (j.contains("slidermax") && !readDoubles(j["slidermax"], out.displayMaximum)) {
		return fail(path + ".slidermax", "expected a number");
	}
	if (j.contains("increment")) {
		out.increment = j["increment"].get<double>();
	} else if (j.contains("delta")) {
		out.increment = j["delta"].get<double>();
	}
	if (j.contains("digits")) {
		out.digits = j["digits"].get<int>();
	}
	if (j.contains("flags")) {
		const auto& f = j["flags"];
		ParsedFlags parsed;
		if (f.is_string()) {
			parsed = parseFlags(f.get<std::string>());
		} else if (f.is_array()) {
			std::vector<std::string> names;
			for (const auto& e : f) {
				if (!e.is_string()) {
					return fail(path + ".flags", "expected flag names");
				}
				names.push_back(e.get<std::string>());
			}
			parsed = parseFlags(names);
		} else if (f.is_object()) {
			std::vector<std::string> names;
			for (const auto& [name, on] : f.items()) {
				names.push_back((on.is_boolean() && !on.get<bool>() ? "-" : "+") + name);
			}
			parsed = parseFlags(names);
		} else {
			return fail(path + ".flags", "expected a string, array, or object");
		}
		if (!parsed.unknown.empty()) {
			return fail(path + ".flags", "unknown flag " + parsed.unknown.front());
		}
		out.hostFlags = parsed.host;
		out.appFlags = parsed.app;
	}
	if (j.contains("options") || j.contains("items")) {
		const auto& items = j.contains("options") ? j["options"] : j["items"];
		if (!items.is_array()) {
			return fail(path + ".options", "expected an array");
		}
		for (const auto& item : items) {
			ChoiceOption option;
			if (item.is_string()) {
				option.label = item.get<std::string>();
				option.key = option.label;
			} else if (item.is_object()) {
				option.key = item.value("key", "");
				option.label = item.value("label", option.key);
			} else {
				return fail(path + ".options", "expected strings or objects");
			}
			out.options.push_back(std::move(option));
		}
	}
	if (j.contains("curves")) {
		if (!j["curves"].is_array()) {
			return fail(path + ".curves", "expected an array");
		}
		for (const auto& item : j["curves"]) {
			if (!item.is_object()) {
				return fail(path + ".curves", "expected objects");
			}
			CurveChannel channel;
			channel.key = item.value("key", "");
			channel.label = item.value("label", channel.key);
			if (!parseCurveRole(item.value("role", "remap"), channel.role)) {
				return fail(path + ".curves", "unknown role");
			}
			if (!parseCurveDomain(item.value("domain", "linear"), channel.domain)) {
				return fail(path + ".curves", "unknown domain");
			}
			out.curves.push_back(std::move(channel));
		}
	}
	if (j.contains("tags")) {
		for (const auto& t : j["tags"]) {
			out.tags.push_back(t.get<std::string>());
		}
	}
	if (j.contains("meta") && j["meta"].is_object()) {
		for (const auto& [name, v] : j["meta"].items()) {
			Value value;
			if (!readValue(v, value)) {
				return fail(path + ".meta." + name, "unreadable value");
			}
			out.meta[name] = std::move(value);
		}
	}
	if (j.contains("visibleWhen")) {
		out.visibleWhen = j["visibleWhen"].get<std::string>();
	}
	if (j.contains("enabledWhen")) {
		out.enabledWhen = j["enabledWhen"].get<std::string>();
	}
	if (j.contains("selector")) {
		out.selector = j["selector"].get<std::string>();
	}
	if (j.contains("alphaParameter")) {
		out.alphaParameter = j["alphaParameter"].get<ParameterId>();
	}
	if (j.contains("alpha")) {
		out.alpha = j["alpha"].get<double>();
	}
	// The kernel binding keys of a metadata record (KernelMetadata.hpp) and the preset browser's switch ride on the
	// meta map.
	for (const auto& [json, meta] : {std::pair<const char*, const char*>{"constant", "kernelConstant"}, {"pixelUnits", "kernelPixelUnits"}, {"allowContinuousConstant", "kernelContinuousConstant"}, {"browser", kPresetBrowserMeta}}) {
		if (j.contains(json)) {
			if (!j[json].is_boolean()) {
				return fail(path + "." + json, "expected a boolean");
			}
			out.meta[meta] = Value(j[json].get<bool>());
		}
	}
	if (j.contains("targetPresets")) {
		const auto& presets = j["targetPresets"];
		if (!presets.is_object()) {
			return fail(path + ".targetPresets", "expected an object keyed by option");
		}
		for (const auto& [option, body] : presets.items()) {
			if (!body.is_object()) {
				return fail(path + ".targetPresets." + option, "expected an object");
			}
			TargetPreset preset;
			if (body.contains("values") && body["values"].is_object()) {
				for (const auto& [key, v] : body["values"].items()) {
					Value value;
					if (!readValue(v, value)) {
						return fail(path + ".targetPresets." + option + ".values." + key, "unreadable value");
					}
					preset.values[key] = std::move(value);
				}
			}
			for (const char* section : {"flags", "tags"}) {
				if (!body.contains(section) || !body[section].is_object()) {
					continue;
				}
				for (const auto& [key, list] : body[section].items()) {
					std::vector<std::string> names;
					if (list.is_string()) {
						names.push_back(list.get<std::string>());
					} else if (list.is_array()) {
						for (const auto& e : list) {
							if (!e.is_string()) {
								return fail(path + ".targetPresets." + option + "." + section + "." + key, "expected strings");
							}
							names.push_back(e.get<std::string>());
						}
					} else {
						return fail(path + ".targetPresets." + option + "." + section + "." + key, "expected a string or array");
					}
					(std::string_view(section) == "flags" ? preset.flags : preset.tags)[key] = std::move(names);
				}
			}
			if (body.contains("meta") && body["meta"].is_object()) {
				for (const auto& [key, entries] : body["meta"].items()) {
					if (!entries.is_object()) {
						return fail(path + ".targetPresets." + option + ".meta." + key, "expected an object");
					}
					for (const auto& [name, v] : entries.items()) {
						Value value;
						if (!readValue(v, value)) {
							return fail(path + ".targetPresets." + option + ".meta." + key + "." + name, "unreadable value");
						}
						preset.meta[key][name] = std::move(value);
					}
				}
			}
			if (body.contains("labels") && body["labels"].is_object()) {
				for (const auto& [key, label] : body["labels"].items()) {
					if (!label.is_string()) {
						return fail(path + ".targetPresets." + option + ".labels." + key, "expected a string");
					}
					preset.labels[key] = label.get<std::string>();
				}
			}
			out.targetPresets[option] = std::move(preset);
		}
	}
	if (j.contains("hosts") && j["hosts"].is_object()) {
		for (const auto& [host, o] : j["hosts"].items()) {
			HostOverride override;
			override.exclude = o.value("exclude", false);
			if (o.contains("label")) {
				override.label = o["label"].get<std::string>();
			}
			out.hosts[host] = std::move(override);
		}
	}
	if (j.contains("parameters")) {
		if (Error e = readParameters(j["parameters"], path + ".parameters", out.children)) {
			return e;
		}
	}
	return Error::none();
}

Json writeParameter(const ParameterSpec& spec)
{
	Json j;
	j["id"] = spec.id;
	j["key"] = spec.key;
	j["type"] = std::string(toString(spec.type));
	j["label"] = spec.label;
	if (!spec.hint.empty()) {
		j["hint"] = spec.hint;
	}
	if (spec.parent != kParameterIdRoot) {
		j["parent"] = spec.parent;
	}
	if (spec.fractionalDefault && spec.defaultValue.is<Point2D>()) {
		j["x"] = spec.defaultValue.as<Point2D>().x;
		j["y"] = spec.defaultValue.as<Point2D>().y;
	} else if (!spec.defaultValue.empty()) {
		j["default"] = writeValue(spec.defaultValue);
	}
	if (!spec.resetValue.empty()) {
		j["resetvalue"] = writeValue(spec.resetValue);
	}
	if (!spec.minimum.empty()) {
		j["minimum"] = spec.minimum;
	}
	if (!spec.maximum.empty()) {
		j["maximum"] = spec.maximum;
	}
	if (!spec.displayMinimum.empty()) {
		j["slidermin"] = spec.displayMinimum;
	}
	if (!spec.displayMaximum.empty()) {
		j["slidermax"] = spec.displayMaximum;
	}
	if (spec.increment != 0) {
		j["increment"] = spec.increment;
	}
	if (spec.digits != 2) {
		j["digits"] = spec.digits;
	}
	const std::vector<std::string> names = flagNames(spec.hostFlags, spec.appFlags);
	if (!names.empty()) {
		j["flags"] = names;
	}
	if (!spec.options.empty()) {
		Json options = Json::array();
		for (const ChoiceOption& o : spec.options) {
			options.push_back(Json{{"key", o.key}, {"label", o.label}});
		}
		j["options"] = options;
	}
	if (!spec.curves.empty()) {
		Json curves = Json::array();
		for (const CurveChannel& c : spec.curves) {
			curves.push_back(Json{{"key", c.key}, {"label", c.label}, {"role", toString(c.role)}, {"domain", toString(c.domain)}});
		}
		j["curves"] = curves;
	}
	if (!spec.tags.empty()) {
		j["tags"] = spec.tags;
	}
	Json specMeta = Json::object();
	for (const auto& [name, v] : spec.meta) {
		if (name == "kernelConstant") {
			j["constant"] = v.toBool(false);
		} else if (name == "kernelPixelUnits") {
			j["pixelUnits"] = v.toBool(false);
		} else if (name == "kernelContinuousConstant") {
			j["allowContinuousConstant"] = v.toBool(false);
		} else if (name == kPresetBrowserMeta) {
			j["browser"] = v.toBool(false);
		} else {
			specMeta[name] = writeValue(v);
		}
	}
	if (!specMeta.empty()) {
		j["meta"] = specMeta;
	}
	if (!spec.visibleWhen.empty()) {
		j["visibleWhen"] = spec.visibleWhen;
	}
	if (!spec.enabledWhen.empty()) {
		j["enabledWhen"] = spec.enabledWhen;
	}
	if (!spec.selector.empty()) {
		j["selector"] = spec.selector;
	}
	if (spec.alphaParameter != kParameterIdNone) {
		j["alphaParameter"] = spec.alphaParameter;
	}
	if (spec.alpha != 1.0) {
		j["alpha"] = spec.alpha;
	}
	if (!spec.targetPresets.empty()) {
		Json presets = Json::object();
		for (const auto& [option, preset] : spec.targetPresets) {
			Json body = Json::object();
			if (!preset.values.empty()) {
				Json values = Json::object();
				for (const auto& [key, v] : preset.values) {
					values[key] = writeValue(v);
				}
				body["values"] = values;
			}
			if (!preset.flags.empty()) {
				body["flags"] = preset.flags;
			}
			if (!preset.tags.empty()) {
				body["tags"] = preset.tags;
			}
			if (!preset.meta.empty()) {
				Json meta = Json::object();
				for (const auto& [key, entries] : preset.meta) {
					Json inner = Json::object();
					for (const auto& [name, v] : entries) {
						inner[name] = writeValue(v);
					}
					meta[key] = inner;
				}
				body["meta"] = meta;
			}
			if (!preset.labels.empty()) {
				body["labels"] = preset.labels;
			}
			presets[option] = body;
		}
		j["targetPresets"] = presets;
	}
	if (!spec.hosts.empty()) {
		Json hosts = Json::object();
		for (const auto& [host, o] : spec.hosts) {
			Json entry;
			entry["exclude"] = o.exclude;
			if (o.label) {
				entry["label"] = *o.label;
			}
			hosts[host] = entry;
		}
		j["hosts"] = hosts;
	}
	if (!spec.children.empty()) {
		Json children = Json::array();
		for (const ParameterSpec& c : spec.children) {
			children.push_back(writeParameter(c));
		}
		j["parameters"] = children;
	}
	return j;
}

/*! `section` names the part being read, for a problem the library throws. */
Error readManifest(const Json& root, std::string& section, EffectManifest& out)
{
	if (!root.is_object()) {
		return fail("$", "expected an object");
	}
	EffectManifest m;
	m.schemaVersion = root.value("schemaVersion", 1u);
	if (root.contains("effect")) {
		section = "$.effect";
		const auto& e = root["effect"];
		if (!e.is_object()) {
			return fail("$.effect", "expected an object");
		}
		m.identity.ofxId = e.value("ofxId", "");
		m.identity.uuid = e.value("uuid", "");
		m.identity.name = e.value("name", "");
		m.identity.shortName = e.value("shortName", "");
		m.identity.grouping = e.value("grouping", e.value("group", ""));
		m.identity.description = e.value("description", "");
		m.identity.author = e.value("author", "");
		m.identity.productId = e.value("productId", "");
		if (e.contains("kind") && !parseEffectKind(e["kind"].get<std::string>(), m.identity.kind)) {
			return fail("$.effect.kind", "unknown kind");
		}
		if (e.contains("contexts")) {
			for (const auto& c : e["contexts"]) {
				EffectKind kind{};
				if (!parseEffectKind(c.get<std::string>(), kind)) {
					return fail("$.effect.contexts", "unknown kind");
				}
				m.identity.extraContexts.push_back(kind);
			}
		}
		if (e.contains("version")) {
			const auto& v = e["version"];
			if (v.is_string()) {
				if (!Version::parse(v.get<std::string>(), m.version)) {
					return fail("$.effect.version", "expected major.minor.patch");
				}
			} else if (v.is_object()) {
				m.version = Version{v.value("major", 1u), v.value("minor", 0u), v.value("patch", 0u)};
			} else if (v.is_number_unsigned()) {
				m.version = Version{v.get<unsigned>(), 0, 0};
			} else {
				return fail("$.effect.version", "expected a string, object, or integer");
			}
		}
		if (e.contains("deprecatedMajors")) {
			for (const auto& d : e["deprecatedMajors"]) {
				m.deprecatedMajors.push_back(d.get<unsigned>());
			}
		}
		if (e.contains("priorUuids")) {
			for (const auto& u : e["priorUuids"]) {
				m.priorUuids.push_back(u.get<std::string>());
			}
		}
		if (e.contains("capabilities")) {
			const auto& c = e["capabilities"];
			Capabilities& cap = m.capabilities;
			cap.supportsTiles = c.value("tiles", cap.supportsTiles);
			cap.supportsMultiResolution = c.value("multiResolution", cap.supportsMultiResolution);
			cap.temporalClipAccess = c.value("temporalAccess", cap.temporalClipAccess);
			cap.hostFrameThreading = c.value("hostFrameThreading", cap.hostFrameThreading);
			cap.noSpatialAwareness = c.value("noSpatialAwareness", cap.noSpatialAwareness);
			cap.cpuRender = c.value("cpuFallback", cap.cpuRender);
			cap.colorManagement = c.value("colorManagement", cap.colorManagement);
			cap.frameVarying = c.value("frameVarying", cap.frameVarying);
			if (c.contains("depths")) {
				cap.depths.clear();
				for (const auto& d : c["depths"]) {
					BitDepth depth{};
					if (!parseBitDepth(d.get<std::string>(), depth)) {
						return fail("$.effect.capabilities.depths", "unknown depth");
					}
					cap.depths.push_back(depth);
				}
			}
			if (c.contains("gpu")) {
				for (const auto& g : c["gpu"]) {
					const std::string name = g.get<std::string>();
					if (name == "metal") {
						cap.metalRender = true;
					} else if (name == "cuda") {
						cap.cudaRender = true;
					} else if (name == "opencl") {
						cap.openCLRender = true;
					} else if (name == "opengl") {
						cap.openGLRender = true;
					} else {
						return fail("$.effect.capabilities.gpu", "unknown GPU API " + name);
					}
				}
			}
			if (c.contains("threadSafety")) {
				const std::string s = c["threadSafety"].get<std::string>();
				if (s == "unsafe") {
					cap.threadSafety = ThreadSafety::Unsafe;
				} else if (s == "instance") {
					cap.threadSafety = ThreadSafety::InstanceSafe;
				} else if (s == "full") {
					cap.threadSafety = ThreadSafety::FullySafe;
				} else {
					return fail("$.effect.capabilities.threadSafety", "expected unsafe, instance, or full");
				}
			}
		}
		if (e.contains("properties") && e["properties"].is_object()) {
			for (const auto& [name, v] : e["properties"].items()) {
				Value value;
				if (!readValue(v, value)) {
					return fail("$.effect.properties." + name, "unreadable value");
				}
				m.properties[name] = std::move(value);
			}
		}
	}
	if (root.contains("licensing")) {
		section = "$.licensing";
		const Json& l = root["licensing"];
		if (!l.is_object()) {
			return fail("$.licensing", "expected an object");
		}
		LicensingSpec& spec = m.licensing;
		spec.provider = l.value("provider", "");
		spec.productId = l.value("productId", "");
		spec.productVersion = l.value("productVersion", "");
		spec.licensedVersion = l.value("licensedVersion", "");
		spec.releaseDate = l.value("releaseDate", "");
		spec.watermarkUnlicensed = l.value("watermarkUnlicensed", true);
		spec.watermarkTrial = l.value("watermarkTrial", false);
		spec.showBuyButton = l.value("showBuyButton", true);
		spec.showProductButton = l.value("showProductButton", true);
		spec.autoChecking = l.value("autoChecking", true);
		for (const auto& [name, target] : {std::pair<const char*, std::optional<WatermarkConfiguration>*>{"unlicensedWatermark", &spec.unlicensedWatermark}, {"trialWatermark", &spec.trialWatermark}}) {
			if (!l.contains(name)) {
				continue;
			}
			if (!l[name].is_object()) {
				return fail(std::string("$.licensing.") + name, "expected an object");
			}
			std::map<std::string, Value> dictionary;
			for (const auto& [field, v] : l[name].items()) {
				Value value;
				if (!readValue(v, value)) {
					return fail(std::string("$.licensing.") + name + "." + field, "unreadable value");
				}
				dictionary[field] = std::move(value);
			}
			WatermarkConfiguration configuration = std::string(name) == "trialWatermark" ? WatermarkConfiguration::trial("") : WatermarkConfiguration::unlicensed("");
			if (Error e = configuration.apply(dictionary)) {
				return fail(std::string("$.licensing.") + name, e.message());
			}
			*target = configuration;
		}
		if (l.contains("settings")) {
			if (!l["settings"].is_object()) {
				return fail("$.licensing.settings", "expected an object");
			}
			for (const auto& [name, v] : l["settings"].items()) {
				Value value;
				if (!readValue(v, value)) {
					return fail("$.licensing.settings." + name, "unreadable value");
				}
				spec.settings[name] = std::move(value);
			}
		}
	}
	if (root.contains("clips")) {
		section = "$.clips";
		if (!root["clips"].is_array()) {
			return fail("$.clips", "expected an array");
		}
		for (const auto& c : root["clips"]) {
			ClipSpec clip;
			clip.name = c.value("name", "");
			clip.label = c.value("label", clip.name);
			clip.optional = c.value("optional", false);
			clip.isMask = c.value("mask", false);
			clip.temporalAccess = c.value("temporalAccess", false);
			m.clips.push_back(std::move(clip));
		}
	}
	if (root.contains("parameters")) {
		section = "$.parameters";
		if (Error e = readParameters(root["parameters"], "$.parameters", m.parameters)) {
			return e;
		}
	}
	if (root.contains("presets")) {
		section = "$.presets";
		if (!root["presets"].is_array()) {
			return fail("$.presets", "expected an array");
		}
		int index = 0;
		for (const auto& entry : root["presets"]) {
			const std::string path = "$.presets[" + std::to_string(index++) + "]";
			if (!entry.is_object()) {
				return fail(path, "expected an object");
			}
			ManifestPreset preset;
			preset.name = entry.value("name", "");
			preset.tag = entry.value("tag", "");
			preset.category = entry.value("category", "");
			preset.thumbnail = entry.value("thumbnail", "");
			preset.preview = entry.value("preview", "");
			if (entry.contains("values") && entry["values"].is_object()) {
				for (const auto& [key, v] : entry["values"].items()) {
					Value value;
					if (!readValue(v, value)) {
						return fail(path + ".values." + key, "unreadable value");
					}
					preset.values[key] = std::move(value);
				}
			}
			if (entry.contains("tags") && entry["tags"].is_object()) {
				for (const auto& [key, list] : entry["tags"].items()) {
					if (!list.is_array()) {
						return fail(path + ".tags." + key, "expected an array");
					}
					for (const auto& t : list) {
						if (!t.is_string()) {
							return fail(path + ".tags." + key, "expected strings");
						}
						preset.tags[key].push_back(t.get<std::string>());
					}
				}
			}
			if (entry.contains("meta") && entry["meta"].is_object()) {
				for (const auto& [key, entries] : entry["meta"].items()) {
					if (!entries.is_object()) {
						return fail(path + ".meta." + key, "expected an object");
					}
					for (const auto& [name, v] : entries.items()) {
						Value value;
						if (!readValue(v, value)) {
							return fail(path + ".meta." + key + "." + name, "unreadable value");
						}
						preset.meta[key][name] = std::move(value);
					}
				}
			}
			m.presets.push_back(std::move(preset));
		}
	}
	if (root.contains("about")) {
		section = "$.about";
		const auto& about = root["about"];
		if (!about.is_object()) {
			return fail("$.about", "expected an object");
		}
		m.about.name = about.value("name", "About");
		m.about.mainText = about.value("mainText", "");
		if (about.contains("entries")) {
			if (!about["entries"].is_array()) {
				return fail("$.about.entries", "expected an array");
			}
			int index = 0;
			for (const auto& e : about["entries"]) {
				const std::string path = "$.about.entries[" + std::to_string(index++) + "]";
				if (!e.is_object()) {
					return fail(path, "expected an object");
				}
				AboutEntry entry;
				const std::string kind = e.value("kind", "link");
				if (kind == "link") {
					entry.kind = AboutEntry::Kind::Link;
				} else if (kind == "separator") {
					entry.kind = AboutEntry::Kind::Separator;
				} else if (kind == "text") {
					entry.kind = AboutEntry::Kind::Text;
				} else if (kind == "dialog") {
					entry.kind = AboutEntry::Kind::Dialog;
				} else {
					return fail(path + ".kind", "unknown kind " + kind);
				}
				entry.label = e.value("label", "");
				entry.url = e.value("url", "");
				entry.dialogText = e.value("text", "");
				if (e.contains("fallbacks")) {
					for (const auto& f : e["fallbacks"]) {
						if (!f.is_string()) {
							return fail(path + ".fallbacks", "expected strings");
						}
						entry.fallbacks.push_back(f.get<std::string>());
					}
				}
				m.about.entries.push_back(std::move(entry));
			}
		}
	}
	if (root.contains("migrations")) {
		section = "$.migrations";
		for (const auto& mig : root["migrations"]) {
			Migration migration;
			migration.fromSchemaVersion = mig.value("from", 0u);
			if (mig.contains("rename") && mig["rename"].is_object()) {
				for (const auto& [from, to] : mig["rename"].items()) {
					migration.renames[from] = to.get<std::string>();
				}
			}
			m.migrations.push_back(std::move(migration));
		}
	}
	out = std::move(m);
	return Error::none();
}

}  // namespace

Error parseParameterListJson(std::string_view json, std::vector<ParameterSpec>& out)
{
	Json root = Json::parse(json, nullptr, false, true);
	if (root.is_discarded()) {
		return fail("$", "not valid JSON");
	}
	std::vector<ParameterSpec> specs;
	if (Error e = readParameters(root, "$", specs)) {
		return e;
	}
	out = std::move(specs);
	return Error::none();
}

Error parseManifestJson(std::string_view json, EffectManifest& out)
{
	const Json root = Json::parse(json, nullptr, false, true);
	if (root.is_discarded()) {
		return fail("$", "not valid JSON");
	}
	std::string section = "$";
	try {
		return readManifest(root, section, out);
	} catch (const Json::exception& problem) {
		return wrongType(section, problem);
	}
}

std::string writeManifestJson(const EffectManifest& m)
{
	Json root;
	root["schemaVersion"] = m.schemaVersion;
	Json effect;
	effect["ofxId"] = m.identity.ofxId;
	effect["uuid"] = m.identity.uuid;
	effect["name"] = m.identity.name;
	if (!m.identity.shortName.empty()) {
		effect["shortName"] = m.identity.shortName;
	}
	if (!m.identity.author.empty()) {
		effect["author"] = m.identity.author;
	}
	if (!m.identity.productId.empty()) {
		effect["productId"] = m.identity.productId;
	}
	effect["grouping"] = m.identity.grouping;
	if (!m.identity.description.empty()) {
		effect["description"] = m.identity.description;
	}
	effect["kind"] = std::string(toString(m.identity.kind));
	if (!m.identity.extraContexts.empty()) {
		Json contexts = Json::array();
		for (EffectKind k : m.identity.extraContexts) {
			contexts.push_back(std::string(toString(k)));
		}
		effect["contexts"] = contexts;
	}
	effect["version"] = m.version.toString();
	if (!m.deprecatedMajors.empty()) {
		effect["deprecatedMajors"] = m.deprecatedMajors;
	}
	if (!m.priorUuids.empty()) {
		effect["priorUuids"] = m.priorUuids;
	}
	Json cap;
	cap["tiles"] = m.capabilities.supportsTiles;
	cap["multiResolution"] = m.capabilities.supportsMultiResolution;
	cap["temporalAccess"] = m.capabilities.temporalClipAccess;
	cap["hostFrameThreading"] = m.capabilities.hostFrameThreading;
	cap["noSpatialAwareness"] = m.capabilities.noSpatialAwareness;
	cap["cpuFallback"] = m.capabilities.cpuRender;
	if (m.capabilities.colorManagement) {
		cap["colorManagement"] = true;
	}
	if (m.capabilities.frameVarying) {
		cap["frameVarying"] = true;
	}
	Json depths = Json::array();
	for (BitDepth d : m.capabilities.depths) {
		depths.push_back(std::string(toString(d)));
	}
	cap["depths"] = depths;
	Json gpu = Json::array();
	if (m.capabilities.metalRender) {
		gpu.push_back("metal");
	}
	if (m.capabilities.cudaRender) {
		gpu.push_back("cuda");
	}
	if (m.capabilities.openCLRender) {
		gpu.push_back("opencl");
	}
	if (m.capabilities.openGLRender) {
		gpu.push_back("opengl");
	}
	cap["gpu"] = gpu;
	switch (m.capabilities.threadSafety) {
	case ThreadSafety::Unsafe: cap["threadSafety"] = "unsafe"; break;
	case ThreadSafety::InstanceSafe: cap["threadSafety"] = "instance"; break;
	case ThreadSafety::FullySafe: cap["threadSafety"] = "full"; break;
	}
	effect["capabilities"] = cap;
	if (!m.properties.empty()) {
		Json props = Json::object();
		for (const auto& [name, v] : m.properties) {
			props[name] = writeValue(v);
		}
		effect["properties"] = props;
	}
	root["effect"] = effect;
	if (!m.licensing.empty()) {
		const LicensingSpec& spec = m.licensing;
		Json l = Json::object();
		l["provider"] = spec.provider;
		if (!spec.productId.empty()) {
			l["productId"] = spec.productId;
		}
		if (!spec.productVersion.empty()) {
			l["productVersion"] = spec.productVersion;
		}
		if (!spec.licensedVersion.empty()) {
			l["licensedVersion"] = spec.licensedVersion;
		}
		if (!spec.releaseDate.empty()) {
			l["releaseDate"] = spec.releaseDate;
		}
		l["watermarkUnlicensed"] = spec.watermarkUnlicensed;
		l["watermarkTrial"] = spec.watermarkTrial;
		l["showBuyButton"] = spec.showBuyButton;
		l["showProductButton"] = spec.showProductButton;
		l["autoChecking"] = spec.autoChecking;
		for (const auto& [name, configuration] : {std::pair<const char*, const std::optional<WatermarkConfiguration>*>{"unlicensedWatermark", &spec.unlicensedWatermark}, {"trialWatermark", &spec.trialWatermark}}) {
			if (!configuration->has_value()) {
				continue;
			}
			Json mark = Json::object();
			for (const auto& [field, v] : (*configuration)->toDictionary()) {
				mark[field] = writeValue(v);
			}
			l[name] = mark;
		}
		if (!spec.settings.empty()) {
			Json settings = Json::object();
			for (const auto& [name, v] : spec.settings) {
				settings[name] = writeValue(v);
			}
			l["settings"] = settings;
		}
		root["licensing"] = l;
	}
	if (!m.clips.empty()) {
		Json clips = Json::array();
		for (const ClipSpec& c : m.clips) {
			clips.push_back(Json{{"name", c.name}, {"label", c.label}, {"optional", c.optional}, {"mask", c.isMask}, {"temporalAccess", c.temporalAccess}});
		}
		root["clips"] = clips;
	}
	Json parameters = Json::array();
	for (const ParameterSpec& p : m.parameters) {
		parameters.push_back(writeParameter(p));
	}
	root["parameters"] = parameters;
	if (!m.presets.empty()) {
		Json presets = Json::array();
		for (const ManifestPreset& preset : m.presets) {
			Json entry;
			entry["name"] = preset.name;
			if (!preset.tag.empty()) {
				entry["tag"] = preset.tag;
			}
			Json values = Json::object();
			for (const auto& [key, v] : preset.values) {
				values[key] = writeValue(v);
			}
			entry["values"] = values;
			if (!preset.tags.empty()) {
				entry["tags"] = preset.tags;
			}
			if (!preset.meta.empty()) {
				Json meta = Json::object();
				for (const auto& [key, entries] : preset.meta) {
					Json inner = Json::object();
					for (const auto& [name, v] : entries) {
						inner[name] = writeValue(v);
					}
					meta[key] = inner;
				}
				entry["meta"] = meta;
			}
			for (const auto& [key, text] : {std::pair{"category", &preset.category}, {"thumbnail", &preset.thumbnail}, {"preview", &preset.preview}}) {
				if (!text->empty()) {
					entry[key] = *text;
				}
			}
			presets.push_back(entry);
		}
		root["presets"] = presets;
	}
	if (!m.about.empty()) {
		Json about;
		about["name"] = m.about.name;
		if (!m.about.mainText.empty()) {
			about["mainText"] = m.about.mainText;
		}
		Json entries = Json::array();
		for (const AboutEntry& e : m.about.entries) {
			Json entry;
			switch (e.kind) {
			case AboutEntry::Kind::Link: entry["kind"] = "link"; break;
			case AboutEntry::Kind::Separator: entry["kind"] = "separator"; break;
			case AboutEntry::Kind::Text: entry["kind"] = "text"; break;
			case AboutEntry::Kind::Dialog: entry["kind"] = "dialog"; break;
			}
			if (!e.label.empty()) {
				entry["label"] = e.label;
			}
			if (!e.url.empty()) {
				entry["url"] = e.url;
			}
			if (!e.dialogText.empty()) {
				entry["text"] = e.dialogText;
			}
			if (!e.fallbacks.empty()) {
				entry["fallbacks"] = e.fallbacks;
			}
			entries.push_back(entry);
		}
		about["entries"] = entries;
		root["about"] = about;
	}
	if (!m.migrations.empty()) {
		Json migrations = Json::array();
		for (const Migration& mig : m.migrations) {
			Json entry;
			entry["from"] = mig.fromSchemaVersion;
			Json rename = Json::object();
			for (const auto& [from, to] : mig.renames) {
				rename[from] = to;
			}
			entry["rename"] = rename;
			migrations.push_back(entry);
		}
		root["migrations"] = migrations;
	}
	return root.dump(2);
}

OFXGRIP_FXGRIP_NAMESPACE_END
