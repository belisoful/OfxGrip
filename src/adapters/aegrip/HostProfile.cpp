// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/HostProfile.hpp>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

std::string_view toString(HostApp app) noexcept
{
	switch (app) {
	case HostApp::AfterEffects: return "After Effects";
	case HostApp::PremierePro: return "Premiere Pro";
	case HostApp::Unknown: break;
	}
	return "OpenFX";
}

std::string_view toString(Capability capability) noexcept
{
	switch (capability) {
	case Capability::MultiFrameRendering: return "MultiFrameRendering";
	case Capability::ParameterWrites: return "ParameterWrites";
	case Capability::OutputLargerThanLayer: return "OutputLargerThanLayer";
	case Capability::OtherTimes: return "OtherTimes";
	case Capability::Point3DParameter: return "Point3DParameter";
	case Capability::ButtonParameter: return "ButtonParameter";
	case Capability::CustomUI: return "CustomUI";
	case Capability::ParameterEnabledState: return "ParameterEnabledState";
	case Capability::UserInterface: return "UserInterface";
	case Capability::CustomUIOnStandardParameters: return "CustomUIOnStandardParameters";
	case Capability::CompositionScene: return "CompositionScene";
	case Capability::SharedEffectData: return "SharedEffectData";
	case Capability::ClipInfo: return "ClipInfo";
	}
	return "Unknown";
}

bool HostProfile::supports(Capability capability) const noexcept
{
	const HostCapabilities& host = native_->capabilities;
	switch (capability) {
	case Capability::OutputLargerThanLayer: return host.supportsMultiResolution;
	case Capability::OtherTimes: return host.temporalClipAccess;
	case Capability::CustomUI:
	case Capability::CustomUIOnStandardParameters: return host.supportsOverlays && !host.isBackground;
	case Capability::UserInterface: return !host.isBackground;
	case Capability::MultiFrameRendering:
	case Capability::ParameterWrites:
	case Capability::Point3DParameter:
	case Capability::ButtonParameter:
	case Capability::ParameterEnabledState:
	case Capability::SharedEffectData:
		return true;
	case Capability::CompositionScene:
	case Capability::ClipInfo:
		return false;
	}
	return false;
}

OFXGRIP_AEGRIP_NAMESPACE_END
