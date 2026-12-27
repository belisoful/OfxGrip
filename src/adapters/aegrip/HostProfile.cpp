// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/HostProfile.hpp>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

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
	}
	return "Unknown";
}

bool HostProfile::supports(Capability capability) const noexcept
{
	const HostCapabilities& host = native_->capabilities;
	switch (capability) {
	case Capability::OutputLargerThanLayer: return host.supportsMultiResolution;
	case Capability::OtherTimes: return host.temporalClipAccess;
	case Capability::CustomUI: return host.supportsOverlays && !host.isBackground;
	case Capability::UserInterface: return !host.isBackground;
	case Capability::MultiFrameRendering:
	case Capability::ParameterWrites:
	case Capability::Point3DParameter:
	case Capability::ButtonParameter:
	case Capability::ParameterEnabledState:
		return true;
	}
	return false;
}

OFXGRIP_AEGRIP_NAMESPACE_END
