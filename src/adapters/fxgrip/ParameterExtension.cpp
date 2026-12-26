// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/ParameterExtension.hpp>

#include <ofxgrip/core/Plist.hpp>

#include <algorithm>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

Error unbound()
{
	return Error::make(ErrorCode::NotFound, "The parameter extension is not bound to a parameter");
}

ParameterSpec customSpec(ParameterId id, std::string key, std::string label, std::string defaultText)
{
	ParameterSpec spec;
	spec.id = id;
	spec.key = std::move(key);
	spec.label = std::move(label);
	spec.type = ParameterType::Custom;
	spec.defaultValue = Value(std::move(defaultText));
	return spec;
}

}  // namespace

// ---- ParameterExtension ---------------------------------------------------------------------------

ParameterExtension::ParameterExtension(ParameterSpec spec) : spec_(std::move(spec)) {}

ParameterSpec ParameterExtension::declaration() const
{
	ParameterSpec out = spec_;
	const std::string tag = extensionTag();
	if (std::find(out.tags.begin(), out.tags.end(), tag) == out.tags.end()) {
		out.tags.push_back(tag);
	}
	return out;
}

std::string ParameterExtension::extensionTag() const
{
	return std::string(kParameterExtensionTagPrefix) + name();
}

bool ParameterExtension::load(EffectHost& host, int index)
{
	if (host.services().parameters().spec(spec_.id) == nullptr) {
		return false;
	}
	bound_ = true;
	return Extension::load(host, index);
}

ParameterService* ParameterExtension::parameters() const
{
	return bound_ && host() != nullptr ? &host()->services().parameters() : nullptr;
}

Error ParameterExtension::value(Time time, Value& out) const
{
	ParameterService* service = parameters();
	return service == nullptr ? unbound() : service->get(spec_.id, time, out);
}

Error ParameterExtension::value(Value& out) const
{
	ParameterService* service = parameters();
	return service == nullptr ? unbound() : service->getCurrent(spec_.id, out);
}

Error ParameterExtension::setValue(Time time, const Value& value)
{
	ParameterService* service = parameters();
	return service == nullptr ? unbound() : service->set(spec_.id, time, value);
}

Error ParameterExtension::setValue(const Value& value)
{
	ParameterService* service = parameters();
	return service == nullptr ? unbound() : service->setCurrent(spec_.id, value);
}

// ---- ToggleExtension ------------------------------------------------------------------------------

ToggleExtension::ToggleExtension(ParameterId id, std::string key, std::string label, bool defaultValue)
: ParameterExtension(ParameterSpec::boolParam(id, std::move(key), std::move(label), defaultValue))
{
}

bool ToggleExtension::isOn(Time time) const
{
	Value v;
	return value(time, v).ok() ? v.toBool(spec().defaultValue.toBool(false)) : spec().defaultValue.toBool(false);
}

bool ToggleExtension::isOn() const
{
	Value v;
	return value(v).ok() ? v.toBool(spec().defaultValue.toBool(false)) : spec().defaultValue.toBool(false);
}

Error ToggleExtension::setOn(bool on)
{
	return setValue(Value(on));
}

Error ToggleExtension::setOn(Time time, bool on)
{
	return setValue(time, Value(on));
}

// ---- CustomExtension ------------------------------------------------------------------------------

CustomExtension::CustomExtension(ParameterId id, std::string key, std::string label, std::string defaultText)
: ParameterExtension(customSpec(id, std::move(key), std::move(label), std::move(defaultText)))
{
}

Error CustomExtension::text(Time time, std::string& out) const
{
	Value v;
	if (Error e = value(time, v)) {
		return e;
	}
	out = v.is<std::string>() ? v.as<std::string>() : std::string();
	return Error::none();
}

Error CustomExtension::text(std::string& out) const
{
	Value v;
	if (Error e = value(v)) {
		return e;
	}
	out = v.is<std::string>() ? v.as<std::string>() : std::string();
	return Error::none();
}

Error CustomExtension::setText(const std::string& text)
{
	return setValue(Value(text));
}

Error CustomExtension::setText(Time time, const std::string& text)
{
	return setValue(time, Value(text));
}

namespace {

std::optional<ValueDictionary> decodeDictionary(const std::string& text)
{
	Bytes bytes;
	ValueDictionary out;
	if (text.empty() || !base64Decode(text, bytes) || !ValueDictionary::decode(bytes, out).ok()) {
		return std::nullopt;
	}
	return out;
}

}  // namespace

std::optional<ValueDictionary> CustomExtension::dictionary(Time time) const
{
	std::string t;
	return text(time, t).ok() ? decodeDictionary(t) : std::nullopt;
}

std::optional<ValueDictionary> CustomExtension::dictionary() const
{
	std::string t;
	return text(t).ok() ? decodeDictionary(t) : std::nullopt;
}

Error CustomExtension::setDictionary(const ValueDictionary& dictionary)
{
	return setText(base64Encode(dictionary.encode()));
}

Error CustomExtension::setDictionary(Time time, const ValueDictionary& dictionary)
{
	return setText(time, base64Encode(dictionary.encode()));
}

OFXGRIP_FXGRIP_NAMESPACE_END
