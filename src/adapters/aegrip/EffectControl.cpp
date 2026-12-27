// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/EffectControl.hpp>

#include <algorithm>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

constexpr double kDegreesPerRadian = 57.295779513082320877;

}  // namespace

const ParamSpec* UiParameters::find(ParameterId id, std::initializer_list<ParamType> types) const noexcept
{
	const ParamSpec* spec = params_.find(id);
	return spec != nullptr && std::find(types.begin(), types.end(), spec->type) != types.end() ? spec : nullptr;
}

bool UiParameters::getPoint(ParameterId id, Time, Point2D& out)
{
	if (find(id, {ParamType::Point}) == nullptr) {
		return false;
	}
	out = host_.params().grid().toCanonical(value(PointParam{id}));
	return true;
}

bool UiParameters::setPoint(ParameterId id, Time, const Point2D& value)
{
	return find(id, {ParamType::Point}) != nullptr && set(PointParam{id}, host_.params().grid().fromCanonical(value)).ok();
}

bool UiParameters::getNumber(ParameterId id, Time, double& out)
{
	const ParamSpec* spec = find(id, {ParamType::FloatSlider, ParamType::Angle, ParamType::Checkbox, ParamType::Popup});
	if (spec == nullptr) {
		return false;
	}
	switch (spec->type) {
	case ParamType::Angle:
		out = -value(AngleParam{id}) / kDegreesPerRadian;
		break;
	case ParamType::Checkbox:
		out = value(CheckboxParam{id}) ? 1 : 0;
		break;
	case ParamType::Popup:
		out = value(PopupParam{id});
		break;
	default:
		out = value(FloatSliderParam{id});
		break;
	}
	return true;
}

bool UiParameters::setNumber(ParameterId id, Time, double value)
{
	const ParamSpec* spec = find(id, {ParamType::FloatSlider, ParamType::Angle, ParamType::Checkbox, ParamType::Popup});
	if (spec == nullptr) {
		return false;
	}
	switch (spec->type) {
	case ParamType::Angle:
		return set(AngleParam{id}, -value * kDegreesPerRadian).ok();
	case ParamType::Checkbox:
		return set(CheckboxParam{id}, value != 0).ok();
	case ParamType::Popup:
		return set(PopupParam{id}, static_cast<int>(value)).ok();
	default:
		return set(FloatSliderParam{id}, value).ok();
	}
}

bool UiParameters::hostDrawsHandle(ParameterId id)
{
	return panel_ == ControlPanel::Composition && find(id, {ParamType::Point}) != nullptr;
}

Error UiParameters::refusal() const
{
	return writable_ ? Error::none() : Error::make(ErrorCode::WrongPhase, "The value cannot change now.", "a control changes a value outside a click, a drag, or a key event");
}

ParamWriter UiParameters::writer() const
{
	if (Error error = refusal()) {
		throw OfxGripException(std::move(error));
	}
	return {params_, host_.params()};
}

Instance& UiParameters::editInstance()
{
	if (Error error = refusal()) {
		throw OfxGripException(std::move(error));
	}
	return host_.editInstance();
}

OFXGRIP_AEGRIP_NAMESPACE_END
