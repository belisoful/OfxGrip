// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/features/InstanceTracker.hpp>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

Error InstanceTracker::add(const Instance& instance) const
{
	copies_.started(instance.id());
	return Error::none();
}

std::vector<std::string> InstanceTracker::instances() const
{
	return copies_.ids();
}

OFXGRIP_AEGRIP_NAMESPACE_END
