// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Services.hpp>

OFXGRIP_NAMESPACE_BEGIN

std::string_view toString(Phase phase) noexcept
{
	switch (phase) {
	case Phase::None: return "None";
	case Phase::Load: return "Load";
	case Phase::Describe: return "Describe";
	case Phase::DescribeInContext: return "DescribeInContext";
	case Phase::CreateInstance: return "CreateInstance";
	case Phase::InstanceChanged: return "InstanceChanged";
	case Phase::SyncPrivateData: return "SyncPrivateData";
	case Phase::Interact: return "Interact";
	case Phase::EditScope: return "EditScope";
	case Phase::ClipPreferences: return "ClipPreferences";
	case Phase::Geometry: return "Geometry";
	case Phase::Render: return "Render";
	case Phase::Destroy: return "Destroy";
	case Phase::Unload: return "Unload";
	}
	return "None";
}

bool phaseAllowsParameterWrites(Phase phase) noexcept
{
	switch (phase) {
	case Phase::CreateInstance:
	case Phase::InstanceChanged:
	case Phase::SyncPrivateData:
	case Phase::Interact:
	case Phase::EditScope:
		return true;
	default:
		return false;
	}
}

OFXGRIP_NAMESPACE_END
