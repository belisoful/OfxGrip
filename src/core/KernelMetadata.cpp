// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/KernelMetadata.hpp>

#include <ofxgrip/core/Number.hpp>
#include <ofxgrip/core/Rules.hpp>

#include "JsonValue.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

using Json = nlohmann::json;

constexpr int kMaximumGradientSamples = 8192;

bool identifierStart(char c)
{
	return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '$';
}

bool identifierPart(char c)
{
	return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '$';
}

std::size_t skipSpace(std::string_view text, std::size_t i)
{
	while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i])) != 0) {
		++i;
	}
	return i;
}

Error readRecords(const Json& j, const std::string& path, std::vector<KernelParameter>& out);

/*! Reads a number or an array of numbers under a name, when the record has it. */
Error readLimit(const Json& j, const char* name, const std::string& path, std::vector<double>& out)
{
	if (j.contains(name) && !json::readDoubles(j[name], out)) {
		return json::fail(path + "." + name, "expected a number or array");
	}
	return Error::none();
}

/*! Reads the names of the flags a record turns on: a list of names in a string or an array, where a
    minus turns one off, or an object of booleans. */
Error readFlags(const Json& j, const std::string& path, std::vector<std::string>& out)
{
	std::vector<std::string> names;
	if (j.is_string()) {
		std::string name;
		for (const char c : j.get<std::string>() + " ") {
			if (std::string_view(" ,;|\t\n").find(c) == std::string_view::npos) {
				name.push_back(c);
			} else if (!name.empty()) {
				names.push_back(std::exchange(name, {}));
			}
		}
	} else if (j.is_array()) {
		for (const Json& item : j) {
			if (!item.is_string()) {
				return json::fail(path, "expected flag names");
			}
			names.push_back(item.get<std::string>());
		}
	} else if (j.is_object()) {
		for (const auto& [name, on] : j.items()) {
			if (!on.is_boolean() || on.get<bool>()) {
				names.push_back(name);
			}
		}
	} else {
		return json::fail(path, "expected a string, array, or object");
	}
	for (std::string& name : names) {
		const bool off = name.starts_with('-');
		if (off || name.starts_with('+')) {
			name.erase(0, 1);
		}
		for (char& c : name) {
			c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		}
		if (!off && !name.empty()) {
			out.push_back(std::move(name));
		}
	}
	return Error::none();
}

/*! Reads what a record says about its control. */
Error readControl(const Json& j, const std::string& path, KernelParameter& out)
{
	if (j.contains("hint")) {
		out.hint = j["hint"].get<std::string>();
	} else if (j.contains("description")) {
		out.hint = j["description"].get<std::string>();
	}
	if (j.contains("displayRange")) {
		const Json& range = j["displayRange"];
		if (!range.is_array() || range.size() != 2 || !json::readDoubles(range[0], out.displayMinimum) || !json::readDoubles(range[1], out.displayMaximum)) {
			return json::fail(path + ".displayRange", "expected [min, max]");
		}
	}
	if (Error e = readLimit(j, "slidermin", path, out.displayMinimum)) {
		return e;
	}
	if (Error e = readLimit(j, "slidermax", path, out.displayMaximum)) {
		return e;
	}
	if (j.contains("increment")) {
		out.increment = j["increment"].get<double>();
	} else if (j.contains("delta")) {
		out.increment = j["delta"].get<double>();
	}
	if (j.contains("digits")) {
		out.digits = integerFrom<int>(j["digits"].get<double>());
	}
	if (j.contains("options") || j.contains("items")) {
		const Json& items = j.contains("options") ? j["options"] : j["items"];
		if (!items.is_array()) {
			return json::fail(path + ".options", "expected an array");
		}
		for (const Json& item : items) {
			if (item.is_string()) {
				out.options.push_back({item.get<std::string>(), item.get<std::string>()});
			} else if (item.is_object()) {
				const std::string key = item.value("key", "");
				out.options.push_back({key, item.value("label", key)});
			} else {
				return json::fail(path + ".options", "expected strings or objects");
			}
		}
	}
	if (j.contains("curves")) {
		if (!j["curves"].is_array()) {
			return json::fail(path + ".curves", "expected an array");
		}
		for (const Json& item : j["curves"]) {
			if (!item.is_object()) {
				return json::fail(path + ".curves", "expected objects");
			}
			CurveChannel channel;
			channel.key = item.value("key", "");
			channel.label = item.value("label", channel.key);
			if (!parseCurveRole(item.value("role", "remap"), channel.role) || !parseCurveDomain(item.value("domain", "linear"), channel.domain)) {
				return json::fail(path + ".curves", "unknown role or domain");
			}
			out.curves.push_back(std::move(channel));
		}
	}
	for (const auto& [name, rule] : {std::pair{"visibleWhen", &out.visibleWhen}, std::pair{"enabledWhen", &out.enabledWhen}}) {
		if (!j.contains(name)) {
			continue;
		}
		if (!j[name].is_string()) {
			return json::fail(path + "." + name, "expected a rule");
		}
		*rule = j[name].get<std::string>();
		Rule parsed;
		if (Error e = Rule::parse(*rule, parsed)) {
			return json::fail(path + "." + name, e.developerMessage());
		}
	}
	if (j.contains("gradientsamples")) {
		const Json& samples = j["gradientsamples"];
		if (!samples.is_number_integer() || samples.get<std::int64_t>() < 2 || samples.get<std::int64_t>() > kMaximumGradientSamples) {
			return json::fail(path + ".gradientsamples", "expected an integer from 2 through " + std::to_string(kMaximumGradientSamples));
		}
		out.gradientSamples = samples.get<int>();
	}
	return j.contains("flags") ? readFlags(j["flags"], path + ".flags", out.flags) : Error::none();
}

/*! The words a parameter record can have, here or in a manifest (`ManifestJson.hpp`). A gradient's
    texture is always 32-bit float, which holds the values of every FxGrip `gradientdepth`. */
constexpr std::string_view kRecordWords[] = {
	"allowContinuousConstant", "alpha", "alphaParameter", "constant", "curves", "default", "delta", "description", "digits", "displayRange", "enabledWhen", "flags",
	"gradientdepth", "gradientdepthtype", "gradientsamples", "hint", "hosts", "id", "increment", "items", "key", "label", "maximum", "meta", "minimum", "name", "options",
	"parameters", "parent", "parentid", "pixelUnits", "range", "resetvalue", "selector", "slidermax", "slidermin", "tags", "targetPresets", "type", "visibleWhen", "x", "y",
};

void collectUnreadWords(const std::vector<KernelParameter>& records, std::vector<std::string>& out)
{
	for (const KernelParameter& record : records) {
		const Json words = Json::parse(record.json);
		for (const auto& [word, value] : words.items()) {
			if (std::find(std::begin(kRecordWords), std::end(kRecordWords), word) == std::end(kRecordWords)) {
				out.push_back(record.key + "." + word);
			}
		}
		collectUnreadWords(record.children, out);
	}
}

Error readRecord(const Json& j, const std::string& path, KernelParameter& out)
{
	if (!j.is_object()) {
		return json::fail(path, "expected an object");
	}
	if (j.contains("id")) {
		if (!j["id"].is_number_unsigned() || j["id"].get<std::uint64_t>() > std::numeric_limits<ParameterId>::max()) {
			return json::fail(path + ".id", "expected an unsigned integer of 32 bits");
		}
		out.id = j["id"].get<ParameterId>();
	}
	if (j.contains("key")) {
		out.key = j["key"].get<std::string>();
	}
	if (j.contains("type") && (!j["type"].is_string() || !parseParameterType(j["type"].get<std::string>(), out.type))) {
		return json::fail(path + ".type", "unknown parameter type");
	}
	if (j.contains("label")) {
		out.label = j["label"].get<std::string>();
	} else if (j.contains("name")) {
		out.label = j["name"].get<std::string>();
	}
	if (j.contains("default") && !json::readValue(j["default"], out.defaultValue)) {
		return json::fail(path + ".default", "unreadable value");
	}
	if (!j.contains("default") && out.type == ParameterType::Point && j.contains("x") && j.contains("y")) {
		if (!j["x"].is_number() || !j["y"].is_number()) {
			return json::fail(path, "expected numbers for x and y");
		}
		out.defaultValue = Value(Point2D{j["x"].get<double>(), j["y"].get<double>()});
		out.fractionalDefault = true;
	}
	if (j.contains("range")) {
		const Json& range = j["range"];
		if (!range.is_array() || range.size() != 2) {
			return json::fail(path + ".range", "expected [min, max]");
		}
		if (!json::readDoubles(range[0], out.minimum) || !json::readDoubles(range[1], out.maximum)) {
			return json::fail(path + ".range", "expected numbers");
		}
	}
	if (Error e = readLimit(j, "minimum", path, out.minimum)) {
		return e;
	}
	if (Error e = readLimit(j, "maximum", path, out.maximum)) {
		return e;
	}
	const std::pair<const char*, bool*> flags[] = {{"constant", &out.constant}, {"pixelUnits", &out.pixelUnits}, {"allowContinuousConstant", &out.allowContinuousConstant}};
	for (const auto& [name, flag] : flags) {
		if (j.contains(name)) {
			if (!j[name].is_boolean()) {
				return json::fail(path + "." + name, "expected a boolean");
			}
			*flag = j[name].get<bool>();
		}
	}
	if (Error e = readControl(j, path, out)) {
		return e;
	}
	if (j.contains("parameters")) {
		if (Error e = readRecords(j["parameters"], path + ".parameters", out.children)) {
			return e;
		}
	}
	out.json = j.dump();
	return Error::none();
}

Error readRecords(const Json& j, const std::string& path, std::vector<KernelParameter>& out)
{
	if (!j.is_array()) {
		return json::fail(path, "expected an array");
	}
	std::size_t index = 0;
	for (const Json& item : j) {
		KernelParameter record;
		if (Error e = readRecord(item, path + "[" + std::to_string(index) + "]", record)) {
			return e;
		}
		out.push_back(std::move(record));
		++index;
	}
	return Error::none();
}

/*! Gives a record without a key, such as a group, one from its label, as OpenFX names every
    parameter. Keyed records bind by their key. */
void deriveKeys(std::vector<KernelParameter>& list)
{
	for (KernelParameter& record : list) {
		if (record.key.empty()) {
			std::string key;
			for (char c : record.label) {
				key.push_back(std::isalnum(static_cast<unsigned char>(c)) != 0 ? c : '_');
			}
			if (key.empty() || std::isdigit(static_cast<unsigned char>(key.front())) != 0) {
				key = "p" + std::to_string(record.id) + (key.empty() ? std::string() : "_" + key);
			}
			record.key = key;
			record.derivedKey = true;
		}
		deriveKeys(record.children);
	}
}

/*! Checks that a record marked constant can fill a specialization constant. */
Error checkConstant(const KernelParameter& record)
{
	if (!record.constant) {
		return Error::none();
	}
	const bool continuous = record.type == ParameterType::Float || record.type == ParameterType::Percent || record.type == ParameterType::Angle;
	if (parameterTypeDimensions(record.type) != 1) {
		return Error::make(ErrorCode::InvalidParameter, "A constant parameter must be a scalar").with("key", record.key);
	}
	if (continuous && !record.allowContinuousConstant) {
		return Error::make(ErrorCode::InvalidParameter, "A continuous parameter binds a specialization constant only with allowContinuousConstant").with("key", record.key);
	}
	return Error::none();
}

/*! Collects the bindings of the keyed records, groups flattened, children before their record. */
Error collectBindings(const std::vector<KernelParameter>& list, std::vector<KernelBinding>& out)
{
	for (const KernelParameter& record : list) {
		if (Error e = collectBindings(record.children, out)) {
			return e;
		}
		if (parameterTypeIsGroup(record.type) || record.derivedKey) {
			continue;
		}
		if (Error e = checkConstant(record)) {
			return e;
		}
		out.push_back({record.id, record.key, record.type, record.constant, record.pixelUnits, record.allowContinuousConstant, false});
	}
	return Error::none();
}

bool isIdentifier(std::string_view text)
{
	return !text.empty() && identifierStart(text.front()) && std::all_of(text.begin(), text.end(), identifierPart);
}

/*! Whether a kernel global of the type holds numbers. */
bool holdsNumbers(ParameterType type)
{
	switch (type) {
	case ParameterType::Float:
	case ParameterType::Angle:
	case ParameterType::Percent:
	case ParameterType::Int:
	case ParameterType::Toggle:
	case ParameterType::Menu:
	case ParameterType::Switch:
	case ParameterType::Point:
	case ParameterType::Point3D:
	case ParameterType::RGB:
	case ParameterType::RGBA:
		return true;
	default:
		return false;
	}
}

/*! Reads the computed values of every block, once all the parameter keys are known. Their identifiers
    descend from the highest that no parameter has. */
Error readValues(const std::vector<Json>& records, KernelMetadata& metadata)
{
	ParameterId next = kParameterIdNone;
	std::size_t index = 0;
	for (const Json& record : records) {
		KernelParameter value;
		if (Error e = readRecord(record, "$.values[" + std::to_string(index++) + "]", value)) {
			return e;
		}
		if (!isIdentifier(value.key)) {
			return Error::make(ErrorCode::InvalidParameter, "A kernel value needs a key that is an identifier").with("key", value.key);
		}
		if (metadata.bindingForKey(value.key) != nullptr) {
			return Error::make(ErrorCode::InvalidParameter, "A kernel value repeats a key").with("key", value.key);
		}
		if (!holdsNumbers(value.type) && value.type != ParameterType::ImageRef) {
			return Error::make(ErrorCode::InvalidParameter, "A kernel value needs a type that holds numbers, or `imageref`").with("key", value.key);
		}
		if (Error e = checkConstant(value)) {
			return e;
		}
		do {
			--next;
		} while (metadata.parameter(next) != nullptr);
		metadata.bindings.push_back({next, value.key, value.type, value.constant, value.pixelUnits, value.allowContinuousConstant, true});
	}
	return Error::none();
}

/*! Reads the frame records of every block, once all the parameter keys are known. */
Error readFrames(const std::vector<Json>& records, KernelMetadata& metadata)
{
	const auto invalid = [&metadata](const char* reason) {
		return Error::make(ErrorCode::InvalidParameter, reason).with("frame", std::to_string(metadata.frames.size()));
	};
	for (const Json& record : records) {
		if (!record.is_object()) {
			return invalid("A kernel frame is not an object");
		}
		for (const auto& [name, value] : record.items()) {
			if (name != "key" && name != "offset" && name != "offsetParameter") {
				return invalid("A kernel frame has an unknown key").with("key", name);
			}
		}
		KernelFrame frame;
		if (record.contains("key") && record["key"].is_string()) {
			frame.key = record["key"].get<std::string>();
		}
		if (!isIdentifier(frame.key)) {
			return invalid("A kernel frame needs a key that is an identifier");
		}
		if (metadata.bindingForKey(frame.key) != nullptr || metadata.frameIndexForKey(frame.key) >= 0) {
			return invalid("A kernel frame repeats a key").with("key", frame.key);
		}
		if (!record.contains("offset") || !record["offset"].is_number_integer()) {
			return invalid("A kernel frame needs an offset that is a nonzero integer").with("key", frame.key);
		}
		const std::int64_t offset = record["offset"].get<std::int64_t>();
		if (offset == 0 || offset < std::numeric_limits<int>::min() || offset > std::numeric_limits<int>::max()) {
			return invalid("A kernel frame needs an offset that is a nonzero integer").with("key", frame.key);
		}
		frame.offset = static_cast<int>(offset);
		if (record.contains("offsetParameter")) {
			const Json& name = record["offsetParameter"];
			const KernelBinding* binding = name.is_string() ? metadata.bindingForKey(name.get<std::string>()) : nullptr;
			if (binding == nullptr || binding->type != ParameterType::Int) {
				return invalid("A kernel frame needs an offsetParameter that is the key of an integer parameter").with("key", frame.key);
			}
			frame.offsetParameter = binding->id;
		}
		metadata.frames.push_back(std::move(frame));
	}
	return Error::none();
}

/*! The identifier of the parameter a record names under `name`, when its type is one of `types`, or
    none. */
ParameterId namedParameter(const KernelMetadata& metadata, const Json& name, std::initializer_list<ParameterType> types)
{
	const KernelBinding* binding = name.is_string() ? metadata.bindingForKey(name.get<std::string>()) : nullptr;
	return binding != nullptr && std::find(types.begin(), types.end(), binding->type) != types.end() ? binding->id : kParameterIdNone;
}

/*! Whether a record is an object with every key of `required`, and no key outside it and `optional`. */
bool hasKeys(const Json& record, std::initializer_list<const char*> required, std::string_view optional = {})
{
	if (!record.is_object() || std::any_of(required.begin(), required.end(), [&](const char* name) { return !record.contains(name); })) {
		return false;
	}
	return record.size() == required.size() + (!optional.empty() && record.contains(optional) ? 1 : 0);
}

Error readPlacements(const std::vector<Json>& records, KernelMetadata& metadata)
{
	const auto invalid = [&metadata](const char* reason) {
		return Error::make(ErrorCode::InvalidParameter, reason).with("placement", std::to_string(metadata.placements.size()));
	};
	for (const Json& record : records) {
		if (!hasKeys(record, {"image", "position"}, "scale")) {
			return invalid("A kernel placement has an image, a position, and an optional scale");
		}
		KernelPlacement placement;
		placement.image = namedParameter(metadata, record["image"], {ParameterType::ImageRef});
		placement.position = namedParameter(metadata, record["position"], {ParameterType::Point});
		if (placement.image == kParameterIdNone || metadata.placementOf(placement.image) != nullptr) {
			return invalid("A kernel placement needs the key of an image parameter that no other placement has");
		}
		if (placement.position == kParameterIdNone) {
			return invalid("A kernel placement needs a position that is the key of a point parameter");
		}
		if (record.contains("scale")) {
			placement.scale = namedParameter(metadata, record["scale"], {ParameterType::Float, ParameterType::Percent});
			if (placement.scale == kParameterIdNone) {
				return invalid("A kernel placement needs a scale that is the key of a float or percent parameter");
			}
		}
		metadata.placements.push_back(placement);
	}
	return Error::none();
}

Error readDrawAreas(const std::vector<Json>& records, KernelMetadata& metadata)
{
	const auto invalid = [&metadata](const char* reason) {
		return Error::make(ErrorCode::InvalidParameter, reason).with("drawArea", std::to_string(metadata.drawAreas.size()));
	};
	for (const Json& record : records) {
		KernelDrawArea area;
		if (hasKeys(record, {"corners"})) {
			const Json& corners = record["corners"];
			if (corners.is_array() && corners.size() == 2) {
				area.first = namedParameter(metadata, corners[0], {ParameterType::Point});
				area.second = namedParameter(metadata, corners[1], {ParameterType::Point});
			}
			if (area.first == kParameterIdNone || area.second == kParameterIdNone) {
				return invalid("A kernel draw area needs corners that are the keys of two point parameters");
			}
		} else if (hasKeys(record, {"center", "radius"})) {
			area.first = namedParameter(metadata, record["center"], {ParameterType::Point});
			area.radius = namedParameter(metadata, record["radius"], {ParameterType::Float, ParameterType::Int});
			if (area.first == kParameterIdNone || area.radius == kParameterIdNone) {
				return invalid("A kernel draw area needs a center that is the key of a point parameter, and a radius that is the key of a float or integer parameter");
			}
		} else {
			return invalid("A kernel draw area has corners, or a center and a radius");
		}
		metadata.drawAreas.push_back(area);
	}
	return Error::none();
}

}  // namespace

std::string json5ToJson(std::string_view text)
{
	std::string out;
	out.reserve(text.size() + 16);
	std::size_t i = 0;
	while (i < text.size()) {
		const char c = text[i];
		// Comments.
		if (c == '/' && i + 1 < text.size() && text[i + 1] == '/') {
			while (i < text.size() && text[i] != '\n') {
				++i;
			}
			continue;
		}
		if (c == '/' && i + 1 < text.size() && text[i + 1] == '*') {
			i += 2;
			while (i + 1 < text.size() && !(text[i] == '*' && text[i + 1] == '/')) {
				++i;
			}
			i = i + 2 <= text.size() ? i + 2 : text.size();
			continue;
		}
		// Strings: double-quoted pass through; single-quoted become double-quoted.
		if (c == '"' || c == '\'') {
			const char quote = c;
			out.push_back('"');
			++i;
			while (i < text.size() && text[i] != quote) {
				if (text[i] == '\\' && i + 1 < text.size()) {
					if (text[i + 1] == '\'' ) {
						out.push_back('\'');
					} else {
						out.push_back('\\');
						out.push_back(text[i + 1]);
					}
					i += 2;
					continue;
				}
				if (text[i] == '"' && quote == '\'') {
					out.append("\\\"");
				} else {
					out.push_back(text[i]);
				}
				++i;
			}
			out.push_back('"');
			++i;
			continue;
		}
		// A trailing comma before a closing bracket is dropped.
		if (c == ',') {
			const std::size_t next = skipSpace(text, i + 1);
			if (next < text.size() && (text[next] == '}' || text[next] == ']')) {
				++i;
				continue;
			}
			out.push_back(c);
			++i;
			continue;
		}
		// An unquoted key or a bare word.
		if (identifierStart(c)) {
			std::size_t end = i;
			while (end < text.size() && identifierPart(text[end])) {
				++end;
			}
			const std::string_view word = text.substr(i, end - i);
			const std::size_t next = skipSpace(text, end);
			const bool isKey = next < text.size() && text[next] == ':';
			if (isKey || (word != "true" && word != "false" && word != "null" && word != "Infinity" && word != "NaN")) {
				out.push_back('"');
				out.append(word);
				out.push_back('"');
			} else {
				out.append(word);
			}
			i = end;
			continue;
		}
		// Numbers: `+1`, `.5`, and `5.` complete to JSON forms; hex passes through as decimal.
		if (c == '+' || c == '.' || c == '-' || std::isdigit(static_cast<unsigned char>(c)) != 0) {
			std::size_t end = i;
			if (text[end] == '+' || text[end] == '-') {
				++end;
			}
			if (end + 1 < text.size() && text[end] == '0' && (text[end + 1] == 'x' || text[end + 1] == 'X')) {
				std::size_t h = end + 2;
				unsigned long long value = 0;
				while (h < text.size() && std::isxdigit(static_cast<unsigned char>(text[h])) != 0) {
					const char d = static_cast<char>(std::tolower(static_cast<unsigned char>(text[h])));
					value = value * 16 + static_cast<unsigned long long>(d >= 'a' ? d - 'a' + 10 : d - '0');
					++h;
				}
				if (c == '-') {
					out.push_back('-');
				}
				out.append(std::to_string(value));
				i = h;
				continue;
			}
			while (end < text.size() && (std::isdigit(static_cast<unsigned char>(text[end])) != 0 || text[end] == '.' || text[end] == 'e' || text[end] == 'E' || ((text[end] == '+' || text[end] == '-') && (text[end - 1] == 'e' || text[end - 1] == 'E')))) {
				++end;
			}
			std::string number(text.substr(i, end - i));
			if (!number.empty() && number.front() == '+') {
				number.erase(0, 1);
			}
			if (!number.empty() && number.front() == '.') {
				number.insert(0, "0");
			} else if (number.size() > 1 && number.front() == '-' && number[1] == '.') {
				number.insert(1, "0");
			}
			const std::size_t dot = number.find('.');
			if (dot != std::string::npos && (dot + 1 == number.size() || std::isdigit(static_cast<unsigned char>(number[dot + 1])) == 0)) {
				number.insert(dot + 1, "0");
			}
			out.append(number);
			i = end;
			continue;
		}
		out.push_back(c);
		++i;
	}
	return out;
}

std::vector<std::string> kernelMetadataBlocks(std::string_view source)
{
	std::vector<std::string> blocks;
	std::size_t pos = 0;
	while (pos < source.size()) {
		const std::size_t open = source.find("/*", pos);
		if (open == std::string_view::npos) {
			break;
		}
		// The opener must start a line (leading blanks allowed). An earlier comment ends at `pos`, so
		// blanks alone after it are not the start of a line.
		const std::string_view before = source.substr(pos, open - pos);
		const std::size_t last = before.find_last_not_of(" \t");
		const bool startsLine = last == std::string_view::npos ? pos == 0 : before[last] == '\n';
		const std::size_t close = source.find("*/", open + 2);
		if (close == std::string_view::npos) {
			break;
		}
		if (startsLine) {
			const std::size_t marker = skipSpace(source, open + 2);
			if (source.substr(marker, kKernelMetadataMarker.size()) == kKernelMetadataMarker && (marker + kKernelMetadataMarker.size() >= close || !identifierPart(source[marker + kKernelMetadataMarker.size()]))) {
				blocks.emplace_back(source.substr(marker + kKernelMetadataMarker.size(), close - marker - kKernelMetadataMarker.size()));
			}
		}
		pos = close + 2;
	}
	return blocks;
}

ColorSpace KernelColorSpace::resolve(const ColorSpace& host) const noexcept
{
	ColorSpace space = host;
	if (const std::optional<ColorPrimaries> named = colorPrimariesNamed(primaries)) {
		space.primaries = *named;
	}
	if (transfer == kKernelTransferGamma) {
		space.transfer = host.transfer == ColorTransfer::Linear ? ColorTransfer::Srgb : host.transfer;
	} else if (const std::optional<ColorTransfer> named = colorTransferNamed(transfer)) {
		space.transfer = *named;
	}
	return space;
}

namespace {

/*! Reads the blocks. A field of another type throws `Json::exception`. */
Error readBlocks(std::string_view source, KernelMetadata& out)
{
	KernelMetadata result;
	const std::vector<std::string> blocks = kernelMetadataBlocks(source);
	std::map<std::string, int> seen;
	std::map<std::string, std::vector<Json>> lists{{"values", {}}, {"frames", {}}, {"placements", {}}, {"drawAreas", {}}};
	for (const std::string& body : blocks) {
		const std::string json = json5ToJson(body);
		Json root = Json::parse(json, nullptr, false, true);
		if (root.is_discarded() || !root.is_object()) {
			return Error::make(ErrorCode::Codec, "A kernel metadata block is not a JSON5 object").with("block", std::to_string(result.blockCount + 1));
		}
		for (const auto& [name, value] : root.items()) {
			if (name == "parameters") {
				if (!value.is_array()) {
					return Error::make(ErrorCode::InvalidParameter, "The kernel metadata's parameters are not an array");
				}
				if (Error e = readRecords(value, "$", result.parameters)) {
					return e;
				}
				continue;
			}
			if (const auto list = lists.find(name); list != lists.end()) {
				if (!value.is_array()) {
					return Error::make(ErrorCode::InvalidParameter, "A list of the kernel metadata is not an array").with("key", name);
				}
				list->second.insert(list->second.end(), value.begin(), value.end());
				continue;
			}
			if (seen[name]++ > 0) {
				return Error::make(ErrorCode::InvalidParameter, "A kernel metadata key appears in two blocks").with("key", name);
			}
			if (name == "colorSpace") {
				if (!value.is_object()) {
					return Error::make(ErrorCode::InvalidParameter, "The kernel metadata's colorSpace is not an object");
				}
				if (value.contains("transfer") && value["transfer"].is_string()) {
					result.colorSpace.transfer = value["transfer"].get<std::string>();
				}
				if (value.contains("primaries") && value["primaries"].is_string()) {
					result.colorSpace.primaries = value["primaries"].get<std::string>();
				}
				if (result.colorSpace.transfer != kKernelTransferGamma && !colorTransferNamed(result.colorSpace.transfer)) {
					return Error::make(ErrorCode::InvalidParameter, "The kernel metadata's colorSpace names no transfer").with("transfer", result.colorSpace.transfer);
				}
				if (result.colorSpace.primaries != kKernelPrimariesHost && !colorPrimariesNamed(result.colorSpace.primaries)) {
					return Error::make(ErrorCode::InvalidParameter, "The kernel metadata's colorSpace names no primaries").with("primaries", result.colorSpace.primaries);
				}
				continue;
			}
			if (value.is_boolean()) {
				result.properties[name] = Value(value.get<bool>());
			} else if (value.is_number_integer()) {
				result.properties[name] = Value::whole(value.get<double>());
			} else if (value.is_number_float()) {
				result.properties[name] = Value(value.get<double>());
			} else if (value.is_string()) {
				result.properties[name] = Value(value.get<std::string>());
			} else {
				result.properties[name] = Value(value.dump());
			}
		}
		++result.blockCount;
	}
	deriveKeys(result.parameters);
	collectUnreadWords(result.parameters, result.unreadWords);
	if (Error e = collectBindings(result.parameters, result.bindings)) {
		return e;
	}
	if (Error e = readValues(lists["values"], result)) {
		return e;
	}
	if (Error e = readFrames(lists["frames"], result)) {
		return e;
	}
	if (Error e = readPlacements(lists["placements"], result)) {
		return e;
	}
	if (Error e = readDrawAreas(lists["drawAreas"], result)) {
		return e;
	}
	out = std::move(result);
	return Error::none();
}

}  // namespace

Error KernelMetadata::scan(std::string_view source, KernelMetadata& out)
{
	try {
		return readBlocks(source, out);
	} catch (const Json::exception& e) {
		return Error::make(ErrorCode::InvalidManifest, "The kernel metadata carries a field of the wrong type", e.what());
	}
}

const KernelBinding* KernelMetadata::bindingForKey(std::string_view key) const noexcept
{
	for (const KernelBinding& binding : bindings) {
		if (binding.key == key) {
			return &binding;
		}
	}
	return nullptr;
}

const KernelParameter* KernelMetadata::parameter(ParameterId id) const noexcept
{
	const auto search = [id](const auto& self, const std::vector<KernelParameter>& list) -> const KernelParameter* {
		for (const KernelParameter& record : list) {
			if (record.id == id) {
				return &record;
			}
			if (const KernelParameter* child = self(self, record.children)) {
				return child;
			}
		}
		return nullptr;
	};
	return search(search, parameters);
}

const KernelBinding* KernelMetadata::bindingForId(ParameterId id) const noexcept
{
	for (const KernelBinding& binding : bindings) {
		if (binding.id == id) {
			return &binding;
		}
	}
	return nullptr;
}

const KernelPlacement* KernelMetadata::placementOf(ParameterId image) const noexcept
{
	const auto it = std::find_if(placements.begin(), placements.end(), [image](const KernelPlacement& placement) { return placement.image == image; });
	return it == placements.end() ? nullptr : &*it;
}

int KernelMetadata::frameIndexForKey(std::string_view key) const noexcept
{
	const auto it = std::find_if(frames.begin(), frames.end(), [key](const KernelFrame& frame) { return frame.key == key; });
	return it == frames.end() ? -1 : static_cast<int>(it - frames.begin());
}

std::vector<std::string> KernelMetadata::constantKeys() const
{
	std::vector<std::string> keys;
	for (const KernelBinding& binding : bindings) {
		if (binding.constant) {
			keys.push_back(binding.key);
		}
	}
	return keys;
}

OFXGRIP_NAMESPACE_END
