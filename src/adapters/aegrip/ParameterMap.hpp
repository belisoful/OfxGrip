// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ParameterMap.hpp
	@brief An AEGrip effect's parameters as OpenFX parameters and clips, and the values in both forms.

	The name of a parameter is `p` and its disk ID. A layer parameter is an input clip of that name. A
	point is a `Double2D` in OpenFX's coordinates. A 3D point is a `Double3D` in percentages of the layer,
	because OpenFX gives three dimensions no coordinates. An arbitrary value is the base64 text of its flat
	form. A text is OpenFX's own text parameter. A path is the text of a `PathData` in canonical units, which
	the overlay edits.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Effect.hpp>
#include <ofxgrip/adapters/aegrip/LayerGrid.hpp>
#include <ofxgrip/adapters/aegrip/Parameters.hpp>
#include <ofxgrip/core/Path.hpp>
#include <ofxgrip/ofx/effect/EffectDescriptor.hpp>

#include <map>
#include <string>
#include <string_view>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

class ParameterMap {
public:
	/*! The declaration outlives the map. */
	explicit ParameterMap(const EffectDeclaration& declaration) : declaration_(declaration) {}

	static std::string nameOf(ParameterId id) { return "p" + std::to_string(id); }
	/*! The labels of the two kinds of `panelSwitch`, for a parameter shown as `name`. */
	static std::string controlSwitchLabel(const std::string& name) { return "Show " + name + " Control"; }
	static std::string pathSwitchLabel(const std::string& name) { return "Edit " + name; }

	/*! Declares everything in a context, and learns the native identifiers. */
	void declare(ContextDescriptor& context);

	/*! The native parameter, or `kParameterIdNone` for a layer and one the host does not get. */
	ParameterId nativeId(ParameterId id) const noexcept;
	/*! A parameter or a layer by its OpenFX name, or null. */
	const ParamSpec* find(std::string_view name) const noexcept;
	/*! The checkbox that opens the panel of a parameter's control, or a path in the viewer. */
	const BooleanParam* panelSwitch(ParameterId id) const noexcept;
	const ofxgrip::ButtonParam& options() const noexcept { return options_; }

	/*! `grid` sets the pixels a point is stated in. */
	static Value toHost(const ParamSpec& spec, const ParamValue& value, const LayerGrid& grid);
	/*! An arbitrary value that cannot be read comes back empty. A popup's index without an entry gives the
	    place 0. */
	static ParamValue fromHost(const ParamSpec& spec, const Value& value, const LayerGrid& grid);

	/*! The path of a path parameter in the pixels of `grid`, y down. Empty for a text that holds none. */
	static PathData pathFromHost(const Value& value, const LayerGrid& grid);

	/*! The text the host stores for an arbitrary value, and the value of it. */
	static std::string textOf(const ParamSpec& spec, const void* value);
	/*! Null for a text that does not hold a value of the type. */
	static std::shared_ptr<const void> arbitraryOf(const ParamSpec& spec, std::string_view text);

private:
	void declare(ContextDescriptor& context, const ParamSpec& spec, const GroupParam& parent);
	const EffectDeclaration& declaration_;
	std::map<ParameterId, ParameterId> ids_;
	std::map<std::string, const ParamSpec*, std::less<>> byName_;
	std::map<ParameterId, BooleanParam> switches_;
	ofxgrip::ButtonParam options_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
