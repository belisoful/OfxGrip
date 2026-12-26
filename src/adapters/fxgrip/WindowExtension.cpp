// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/WindowExtension.hpp>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

void WindowExtension::handle(Event& event)
{
	if (event.id == EventId::DestroyInstance) {
		close();
	}
}

std::string WindowExtension::effectName() const
{
	return host() == nullptr ? std::string() : host()->manifest().identity.name;
}

OFXGRIP_FXGRIP_NAMESPACE_END
