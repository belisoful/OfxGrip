// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ParamAccess.hpp
	@brief The parameters of an instance as a feature reaches them, by name.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

class ParamSet;

class ParamAccess {
public:
	struct Control {
		bool secret{false};
		bool enabled{true};
		bool operator==(const Control&) const = default;
	};

	explicit ParamAccess(ParamSet& params) : params_(params) {}
	ParamAccess(const ParamAccess&) = delete;
	ParamAccess& operator=(const ParamAccess&) = delete;

	/*! Whether the instance has the parameter on this host. */
	bool has(std::string_view name) const;
	/*! Every parameter the instance has, in the order it was declared. */
	std::vector<std::string> names() const;
	/*! The value at a time, or at the host's current time without one. */
	Error read(std::string_view name, std::optional<Time> time, Value& out) const;
	/*! Sets the value at the host's current time. */
	Error write(std::string_view name, const Value& value);
	/*! Gives a parameter what another one holds: its value and keyframes, or its current value
	    alone where the types differ. */
	Error copy(std::string_view to, std::string_view from);
	/*! The index of a choice's option, or nothing for another parameter or an unknown option. An
	    option is named by its value, or by its label when it has none. */
	std::optional<int> optionIndex(std::string_view name, std::string_view option) const;
	Error control(std::string_view name, Control& out) const;
	Error setControl(std::string_view name, const Control& control);

private:
	ParamSet& params_;
};

OFXGRIP_NAMESPACE_END
