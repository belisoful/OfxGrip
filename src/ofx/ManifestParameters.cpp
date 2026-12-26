// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The manifest records of the parameters that the native features declare for themselves on a native
// effect.
#include <ofxgrip/core/About.hpp>

OFXGRIP_NAMESPACE_BEGIN

namespace {

ParameterSpec menuRecord(ParameterId id, std::string key, std::string label, std::vector<ChoiceOption> rows)
{
	ParameterSpec spec = ParameterSpec::menuParam(id, std::move(key), std::move(label), std::move(rows), 0);
	spec.hostFlags = HostFlag::NotAnimatable | HostFlag::NoEvaluateOnChange | HostFlag::NoUndo | HostFlag::DontSave;
	spec.appFlags = AppFlag::NoState | AppFlag::PresetNoValue | AppFlag::PresetNoTags | AppFlag::PresetNoMeta;
	return spec;
}

}  // namespace

ParameterSpec aboutMenuParameter(const AboutMenu& menu, ParameterId id, std::string key)
{
	return menuRecord(id, std::move(key), About::label(menu), About::rows(menu));
}

OFXGRIP_NAMESPACE_END
