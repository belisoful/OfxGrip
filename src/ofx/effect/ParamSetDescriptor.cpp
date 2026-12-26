// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/ParamSetDescriptor.hpp>

#include <ofxgrip/ofx/api/Names.hpp>
#include <ofxgrip/ofx/effect/FrameworkParams.hpp>

#include "ofxParam.h"

#include <algorithm>

OFXGRIP_NAMESPACE_BEGIN

ParametricBuilder& ParametricBuilder::point(int curve, double position, double value)
{
	if (curve < 0) {
		set_->fail(Error::make(ErrorCode::InvalidParameter, "A curve's index is 0 or more").with("parameter", declaration_->name));
		return *this;
	}
	if (declaration_->curvePoints.size() <= static_cast<std::size_t>(curve)) {
		declaration_->curvePoints.resize(static_cast<std::size_t>(curve) + 1);
	}
	declaration_->curvePoints[static_cast<std::size_t>(curve)].push_back({position, value});
	return *this;
}

PageBuilder& PageBuilder::skipRow()
{
	declaration_->children.emplace_back(kOfxParamPageSkipRow);
	return *this;
}

PageBuilder& PageBuilder::skipColumn()
{
	declaration_->children.emplace_back(kOfxParamPageSkipColumn);
	return *this;
}

void ParamSetDescriptor::fail(Error error)
{
	if (error_.ok()) {
		error_ = std::move(error);
	}
}

const ParamDeclaration* ParamSetDescriptor::find(std::string_view name) const noexcept
{
	const auto it = std::find_if(declarations_.begin(), declarations_.end(), [&](const ParamDeclaration& d) { return d.name == name; });
	return it == declarations_.end() ? nullptr : &*it;
}

ParamDeclaration& ParamSetDescriptor::reject(const std::string& name, ParamType type, const char* message)
{
	fail(Error::make(ErrorCode::InvalidParameter, message).with("parameter", name));
	ParamDeclaration& rejected = rejected_.emplace_back();
	rejected.name = name;
	rejected.type = type;
	return rejected;
}

ParamDeclaration& ParamSetDescriptor::add(std::string name, ParamType type)
{
	if (std::string_view(name).substr(0, kReservedNamePrefix.size()) == kReservedNamePrefix) {
		return reject(name, type, "Names that start with ofxgrip_ belong to the framework");
	}
	if (name == kParamTransition || name == kParamSourceTime) {
		return reject(name, type, "The host controls this parameter, and the context supplies it");
	}
	return declare(std::move(name), type);
}

ParamDeclaration& ParamSetDescriptor::declare(std::string name, ParamType type)
{
	if (name.empty()) {
		return reject(name, type, "A parameter needs a name");
	}
	if (find(name) != nullptr) {
		return reject(name, type, "Two parameters have the same name");
	}
	ParamDeclaration& declaration = declarations_.emplace_back();
	declaration.name = std::move(name);
	declaration.type = type;
	return declaration;
}

ParamDeclaration& FrameworkParams::declare(ParamSetDescriptor& params, std::string name, ParamType type, ParameterId id)
{
	ParamDeclaration& declaration = params.declare(std::move(name), type);
	if (id != kParameterIdNone) {
		if (Error e = params.ids_.record(declaration.name, id)) {
			params.fail(std::move(e));
		} else {
			declaration.id = id;
		}
	}
	return declaration;
}

void ParamSetDescriptor::declareId(ParamDeclaration& declaration, ParameterId id)
{
	if (Error e = ids_.declare(declaration.name, id)) {
		fail(std::move(e));
		return;
	}
	declaration.id = id;
}

ParameterId ParamSetDescriptor::resolveId(ParamDeclaration& declaration)
{
	const bool rejected = std::any_of(rejected_.begin(), rejected_.end(), [&](const ParamDeclaration& d) { return &d == &declaration; });
	if (declaration.id == kParameterIdNone && !rejected) {
		declaration.id = ids_.resolve(declaration.name);
	}
	return declaration.id;
}

Error ParamSetDescriptor::check(const ParamDeclaration& d) const
{
	const auto invalid = [&](const char* message) { return Error::make(ErrorCode::InvalidParameter, message).with("parameter", d.name); };
	if (!d.parent.empty()) {
		const ParamDeclaration* parent = find(d.parent);
		if (parent == nullptr || parent->type != ParamType::Group) {
			return invalid("The parent is not a group of this context").with("parent", d.parent);
		}
	}
	for (std::size_t i = 0; i < std::min(d.minimum.size(), d.maximum.size()); ++i) {
		if (d.minimum[i] > d.maximum[i]) {
			return invalid("The range ends below its start");
		}
	}
	for (std::size_t i = 0; i < std::min(d.displayMinimum.size(), d.displayMaximum.size()); ++i) {
		if (d.displayMinimum[i] > d.displayMaximum[i]) {
			return invalid("The display range ends below its start");
		}
	}
	switch (d.type) {
	case ParamType::Choice:
		if (d.defaultValue.toInt(0) < 0 || (!d.options.empty() && static_cast<std::size_t>(d.defaultValue.toInt(0)) >= d.options.size())) {
			return invalid("The default is not an entry of the choice");
		}
		break;
	case ParamType::StrChoice: {
		for (std::size_t i = 0; i < d.options.size(); ++i) {
			const bool repeated = std::any_of(d.options.begin(), d.options.begin() + static_cast<std::ptrdiff_t>(i), [&](const ChoiceEntry& o) { return o.value == d.options[i].value; });
			if (d.options[i].value.empty() || repeated) {
				return invalid("Each entry of a string choice needs a value of its own");
			}
		}
		const std::string* value = d.defaultValue.tryAs<std::string>();
		if (value != nullptr && std::none_of(d.options.begin(), d.options.end(), [&](const ChoiceEntry& o) { return o.value == *value; })) {
			return invalid("The default is not an entry of the choice");
		}
		break;
	}
	case ParamType::Parametric:
		if (d.curves < 1 || d.curveSamples < 2 || !(d.curveRange.x < d.curveRange.y)) {
			return invalid("A parametric parameter needs a curve, two samples, and a range");
		}
		if (d.curvePoints.size() > static_cast<std::size_t>(d.curves)) {
			return invalid("A default control point names a curve the parameter lacks");
		}
		break;
	case ParamType::Page:
		for (const std::string& child : d.children) {
			if (child != kOfxParamPageSkipRow && child != kOfxParamPageSkipColumn && find(child) == nullptr) {
				return invalid("A page names a parameter the context lacks").with("child", child);
			}
		}
		break;
	default:
		break;
	}
	return Error::none();
}

Error ParamSetDescriptor::finish()
{
	for (ParamDeclaration& declaration : declarations_) {
		resolveId(declaration);
		fail(check(declaration));
	}
	return error_;
}

OFXGRIP_NAMESPACE_END
