// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ParameterExtension.hpp
	@brief Extensions that are themselves one of the effect's parameters.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripParameterExtension`, with
	`FxGripToggleExtension` and `FxGripCustomExtension`. FxGrip's extension tags its parameter as
	the parameter registers. OpenFX declares parameters at describe, before any instance and
	extension exist, so the declaration comes first:

	- `declaration()` is the manifest entry, tagged `extension:<name>`. A factory appends it in
	  `EffectFactory::augmentManifest` or in an `AddParameters` observer on its describe bus.
	- At load the extension binds to the instance's parameter with the declared ID and declines
	  to load when the host left the parameter out.
	- Reads and writes go through `ParameterService`, so the API events fire.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/adapters/fxgrip/Extension.hpp>
#include <ofxgrip/core/ValueDictionary.hpp>

#include <optional>
#include <string>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The tag prefix that marks a parameter an extension owns. Introduced in OfxGrip 0.5.0. */
inline constexpr std::string_view kParameterExtensionTagPrefix = "extension:";

/*! An extension that owns one parameter. Introduced in OfxGrip 0.5.0. */
class ParameterExtension : public Extension {
public:
	explicit ParameterExtension(ParameterSpec spec);

	/*! The parameter as declared, without the extension tag. */
	const ParameterSpec& spec() const noexcept { return spec_; }
	ParameterId parameterId() const noexcept { return spec_.id; }
	/*! The manifest entry to declare at describe: the spec tagged with `extensionTag()`. */
	ParameterSpec declaration() const;
	/*! `extension:` followed by the extension's name. */
	std::string extensionTag() const;
	/*! Whether the extension loaded against a bound parameter. */
	bool bound() const noexcept { return bound_; }

	std::vector<EventId> interests() const override { return {}; }
	void handle(Event& event) override { (void)event; }
	/*! Binds to the parameter. Declines when the instance has no parameter with the ID. */
	bool load(EffectHost& host, int index) override;

	/*! The value at a time, or the current value. */
	Error value(Time time, Value& out) const;
	Error value(Value& out) const;
	/*! Writes a keyframe at a time, or the current value. The host allows writes only inside
	    certain callbacks or an `EditScope`. */
	Error setValue(Time time, const Value& value);
	Error setValue(const Value& value);

protected:
	ParameterService* parameters() const;

private:
	ParameterSpec spec_;
	bool bound_{false};
};

/*! A Toggle parameter as an extension. Introduced in OfxGrip 0.5.0. */
class ToggleExtension : public ParameterExtension {
public:
	ToggleExtension(ParameterId id, std::string key, std::string label, bool defaultValue);
	std::string name() const override { return "ToggleExtension"; }
	/*! The toggle at a time, or the declared default when the read fails. */
	bool isOn(Time time) const;
	bool isOn() const;
	Error setOn(bool on);
	Error setOn(Time time, bool on);
};

/*! A Custom parameter as an extension. The parameter holds text, by convention base64 of an
    encoded `ValueDictionary`, `PathData`, or `CurveSet` (`CustomInterpolation.hpp`).
    Introduced in OfxGrip 0.5.0. */
class CustomExtension : public ParameterExtension {
public:
	CustomExtension(ParameterId id, std::string key, std::string label, std::string defaultText = {});
	std::string name() const override { return "CustomExtension"; }
	/*! The text at a time, or the current text. */
	Error text(Time time, std::string& out) const;
	Error text(std::string& out) const;
	Error setText(const std::string& text);
	Error setText(Time time, const std::string& text);
	/*! The text decoded as a dictionary, or none when it holds something else. */
	std::optional<ValueDictionary> dictionary(Time time) const;
	std::optional<ValueDictionary> dictionary() const;
	Error setDictionary(const ValueDictionary& dictionary);
	Error setDictionary(Time time, const ValueDictionary& dictionary);
};

OFXGRIP_FXGRIP_NAMESPACE_END
