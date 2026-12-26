// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/KernelMetadata.hpp>

#include "JsonValue.hpp"

#include <cctype>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

using Json = nlohmann::json;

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
	}
	if (j.contains("digits")) {
		out.digits = j["digits"].get<int>();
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
	return j.contains("flags") ? readFlags(j["flags"], path + ".flags", out.flags) : Error::none();
}

Error readRecord(const Json& j, const std::string& path, KernelParameter& out)
{
	if (!j.is_object()) {
		return json::fail(path, "expected an object");
	}
	if (j.contains("id")) {
		if (!j["id"].is_number_unsigned()) {
			return json::fail(path + ".id", "expected an unsigned integer");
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
		if (record.constant) {
			const bool continuous = record.type == ParameterType::Float || record.type == ParameterType::Percent || record.type == ParameterType::Angle;
			if (parameterTypeDimensions(record.type) != 1) {
				return Error::make(ErrorCode::InvalidParameter, "A constant parameter must be a scalar").with("key", record.key);
			}
			if (continuous && !record.allowContinuousConstant) {
				return Error::make(ErrorCode::InvalidParameter, "A continuous parameter binds a specialization constant only with allowContinuousConstant").with("key", record.key);
			}
		}
		out.push_back({record.id, record.key, record.type, record.constant, record.pixelUnits, record.allowContinuousConstant});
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
		// The opener must start a line (leading blanks allowed).
		std::size_t lineStart = open;
		while (lineStart > 0 && source[lineStart - 1] != '\n') {
			--lineStart;
		}
		bool startsLine = true;
		for (std::size_t i = lineStart; i < open; ++i) {
			if (source[i] != ' ' && source[i] != '\t') {
				startsLine = false;
				break;
			}
		}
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

Error KernelMetadata::scan(std::string_view source, KernelMetadata& out)
{
	KernelMetadata result;
	const std::vector<std::string> blocks = kernelMetadataBlocks(source);
	std::map<std::string, int> seen;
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
				result.properties[name] = Value(value.get<int>());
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
	if (Error e = collectBindings(result.parameters, result.bindings)) {
		return e;
	}
	out = std::move(result);
	return Error::none();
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
