// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "ParamAccess.hpp"

#include <ofxgrip/ofx/effect/ParamSet.hpp>

#include "ofxParam.h"

#include <string>

OFXGRIP_NAMESPACE_BEGIN

namespace {

ParamHandle handleOf(const ParamSet& params, std::string_view name)
{
	const ParamDeclaration* declaration = params.declaration(name);
	return declaration == nullptr ? ParamHandle{std::string(name)} : ParamHandle{declaration->name, declaration->id};
}

}  // namespace

bool NativeParamAccess::has(std::string_view name) const
{
	return params_.exists(handleOf(params_, name));
}

std::vector<std::string> NativeParamAccess::names() const
{
	std::vector<std::string> names;
	for (const ParamDeclaration* declaration : params_.declarations()) {
		if (has(declaration->name)) {
			names.push_back(declaration->name);
		}
	}
	return names;
}

Error NativeParamAccess::read(std::string_view name, std::optional<Time> time, Value& out) const
{
	return params_.read(handleOf(params_, name).id, time, out);
}

Error NativeParamAccess::write(std::string_view name, const Value& value)
{
	return params_.write(handleOf(params_, name).id, std::nullopt, value);
}

Error NativeParamAccess::copy(std::string_view to, std::string_view from)
{
	return params_.copy(handleOf(params_, to), handleOf(params_, from));
}

std::optional<int> NativeParamAccess::optionIndex(std::string_view name, std::string_view option) const
{
	const ParamDeclaration* declaration = params_.declaration(name);
	if (declaration == nullptr || declaration->type != ParamType::Choice) {
		return std::nullopt;
	}
	for (std::size_t i = 0; i < declaration->options.size(); ++i) {
		const ChoiceEntry& entry = declaration->options[i];
		if ((entry.value.empty() ? entry.label : entry.value) == option) {
			return static_cast<int>(i);
		}
	}
	return std::nullopt;
}

Error NativeParamAccess::control(std::string_view name, Control& out) const
{
	const ParamHandle param = handleOf(params_, name);
	if (!params_.exists(param)) {
		return Error::make(ErrorCode::NotFound, "The instance has no such parameter").with("parameter", param.name);
	}
	const PropertySet properties = params_.properties(param);
	out.secret = properties.getInt(kOfxParamPropSecret, 0, 0) != 0;
	out.enabled = properties.getInt(kOfxParamPropEnabled, 1, 0) != 0;
	return Error::none();
}

Error NativeParamAccess::setControl(std::string_view name, const Control& wanted)
{
	Control current;
	if (Error e = control(name, current)) {
		return e;
	}
	const ParamHandle param = handleOf(params_, name);
	if (wanted.secret != current.secret) {
		if (Error e = params_.setSecret(param, wanted.secret)) {
			return e;
		}
	}
	return wanted.enabled != current.enabled ? params_.setEnabled(param, wanted.enabled) : Error::none();
}

OFXGRIP_NAMESPACE_END
