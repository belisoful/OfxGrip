// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/StoreProviders.hpp>

#include <ofxgrip/core/FxFactoryLicensing.hpp>
#include <ofxgrip/core/StoreKitLicensing.hpp>

#include <memory>

OFXGRIP_NAMESPACE_BEGIN

namespace {

void registerAll()
{
	LicensingProviders::registerProvider(kFxFactoryProviderName, [](const LicensingSettings&) { return std::make_shared<FxFactoryLicensingProvider>(); });
	LicensingProviders::registerProvider(kStoreKitProviderName, [](const LicensingSettings& settings) { return std::make_shared<StoreKitLicensingProvider>(settings); });
}

}  // namespace

bool registerStoreLicensingProviders()
{
	static const bool added = []() {
		LicensingProviders::addBuiltIns(&registerAll);
		return true;
	}();
	return added;
}

OFXGRIP_NAMESPACE_END
