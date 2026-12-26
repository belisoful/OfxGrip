// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "ParamAccess.hpp"

#include <ofxgrip/ofx/effect/ParamSet.hpp>

#include <string>

OFXGRIP_NAMESPACE_BEGIN

namespace {

ParamHandle handleOf(const ParamSet& params, std::string_view name)
{
	const ParamDeclaration* declaration = params.declaration(name);
	return declaration == nullptr ? ParamHandle{std::string(name)} : ParamHandle{declaration->name, declaration->id};
}

}  // namespace

bool ParamAccess::has(std::string_view name) const
{
	return params_.exists(handleOf(params_, name));
}

std::vector<std::string> ParamAccess::names() const
{
	std::vector<std::string> names;
	for (const ParamDeclaration* declaration : params_.declarations()) {
		if (has(declaration->name)) {
			names.push_back(declaration->name);
		}
	}
	return names;
}

Error ParamAccess::read(std::string_view name, std::optional<Time> time, Value& out) const
{
	return params_.read(handleOf(params_, name).id, time, out);
}

Error ParamAccess::write(std::string_view name, const Value& value)
{
	return params_.write(handleOf(params_, name).id, std::nullopt, value);
}

Error ParamAccess::copy(std::string_view to, std::string_view from)
{
	const ParamDeclaration* target = params_.declaration(to);
	const ParamDeclaration* source = params_.declaration(from);
	if (target != nullptr && source != nullptr && target->type != source->type) {
		Value value;
		if (Error e = read(from, std::nullopt, value)) {
			return e;
		}
		return write(to, value);
	}
	return params_.copy(handleOf(params_, to), handleOf(params_, from));
}

std::optional<int> ParamAccess::optionIndex(std::string_view name, std::string_view option) const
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

Error ParamAccess::control(std::string_view name, Control& out) const
{
	return params_.flags(handleOf(params_, name), out.secret, out.enabled);
}

Error ParamAccess::setControl(std::string_view name, const Control& control)
{
	return params_.setFlags(handleOf(params_, name), control.secret, control.enabled);
}

OFXGRIP_NAMESPACE_END
