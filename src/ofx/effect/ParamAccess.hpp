// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ParamAccess.hpp
	@brief The parameters of an instance as a feature reaches them, by name.

	A native effect binds its parameters in a `ParamSet`, and a manifest-based effect in its
	`ParameterService`. A feature runs on both through this interface.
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

	ParamAccess() = default;
	virtual ~ParamAccess() = default;
	ParamAccess(const ParamAccess&) = delete;
	ParamAccess& operator=(const ParamAccess&) = delete;

	/*! Whether the instance has the parameter on this host. */
	virtual bool has(std::string_view name) const = 0;
	/*! Every parameter the instance has, in the order it was declared. */
	virtual std::vector<std::string> names() const = 0;
	/*! The value at a time, or at the host's current time without one. */
	virtual Error read(std::string_view name, std::optional<Time> time, Value& out) const = 0;
	/*! Sets the value at the host's current time. */
	virtual Error write(std::string_view name, const Value& value) = 0;
	/*! Gives a parameter what another one of its type holds. */
	virtual Error copy(std::string_view to, std::string_view from) = 0;
	/*! The index of a choice's option, or nothing for another parameter or an unknown option. */
	virtual std::optional<int> optionIndex(std::string_view name, std::string_view option) const = 0;
	virtual Error control(std::string_view name, Control& out) const = 0;
	virtual Error setControl(std::string_view name, const Control& control) = 0;
};

/*! The parameters of a native effect. An option of a choice is named by its value, or by its label
    when it has none. */
class NativeParamAccess final : public ParamAccess {
public:
	explicit NativeParamAccess(ParamSet& params) : params_(params) {}

	bool has(std::string_view name) const override;
	std::vector<std::string> names() const override;
	Error read(std::string_view name, std::optional<Time> time, Value& out) const override;
	Error write(std::string_view name, const Value& value) override;
	Error copy(std::string_view to, std::string_view from) override;
	std::optional<int> optionIndex(std::string_view name, std::string_view option) const override;
	Error control(std::string_view name, Control& out) const override;
	Error setControl(std::string_view name, const Control& control) override;

private:
	ParamSet& params_;
};

OFXGRIP_NAMESPACE_END
