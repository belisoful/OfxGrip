// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/features/Debug.hpp>

#include "Menu.hpp"

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr std::string_view kReveal = "reveal";
constexpr std::string_view kHide = "hide";
constexpr std::string_view kFrameworkPrefix = "ofxgrip_";

Error noInstance()
{
	return Error::make(ErrorCode::WrongPhase, "The debug menu has no instance");
}

}  // namespace

std::vector<ChoiceOption> Debug::rows(bool licensing)
{
	std::vector<ChoiceOption> options{{"debug", "Debug"}, {std::string(kReveal), "Reveal hidden parameters"}, {std::string(kHide), "Hide parameters again"}, {std::string(kDebugMenuKeyResetProjectSize), "Reset the full project size"}};
	if (licensing) {
		options.push_back({std::string(kDebugMenuKeyLicenseLicensed), "License: force Licensed"});
		options.push_back({std::string(kDebugMenuKeyLicenseTrial), "License: force Trial"});
		options.push_back({std::string(kDebugMenuKeyLicenseUnlicensed), "License: force Unlicensed"});
		options.push_back({std::string(kDebugMenuKeyLicenseClear), "License: clear override"});
	}
	return options;
}

void Debug::describe(ContextDescriptor& context)
{
	declareMenu(context, kParamName, "Debug", rows(licensing_));
}

Error Debug::created(ImageEffect& effect)
{
	effect_ = &effect;
	return Error::none();
}

void Debug::destroyed(ImageEffect&) noexcept
{
	effect_ = nullptr;
}

Error Debug::changed(ImageEffect& effect, const InstanceChangedArgs& change)
{
	runPickedRow(effect, change, kParamName, [&](std::size_t index) {
		const std::vector<ChoiceOption> options = rows(licensing_);
		const std::string row = index < options.size() ? options[index].key : std::string();
		if (row == kReveal) {
			reveal();
		} else if (row == kHide) {
			hide();
		} else if (row == kDebugMenuKeyResetProjectSize) {
			HostInstance& host = effect.host();
			host.log().info(host.time().resetProjectReference() ? "Debug: the full project size is forgotten; the next action takes the stated size as full"
			                                                    : "Debug: this host keeps no inferred project size");
		}
	});
	return Error::none();
}

Error Debug::reveal()
{
	if (effect_ == nullptr) {
		return noInstance();
	}
	ParamAccess& params = InstanceActions::paramAccess(*effect_);
	Error first;
	for (const std::string& name : params.names()) {
		if (keepHidden_.count(name) != 0 || std::string_view(name).substr(0, kFrameworkPrefix.size()) == kFrameworkPrefix) {
			continue;
		}
		ParamAccess::Control control;
		if (params.control(name, control) || !control.secret) {
			continue;
		}
		control.secret = false;
		if (Error e = params.setControl(name, control)) {
			first = first ? first : e;
			continue;
		}
		revealed_.push_back(name);
	}
	debugMode_ = true;
	return first;
}

Error Debug::hide()
{
	if (effect_ == nullptr) {
		return noInstance();
	}
	ParamAccess& params = InstanceActions::paramAccess(*effect_);
	Error first;
	for (const std::string& name : revealed_) {
		ParamAccess::Control control;
		if (params.control(name, control)) {
			continue;
		}
		control.secret = true;
		if (Error e = params.setControl(name, control)) {
			first = first ? first : e;
		}
	}
	revealed_.clear();
	debugMode_ = false;
	return first;
}

OFXGRIP_NAMESPACE_END
