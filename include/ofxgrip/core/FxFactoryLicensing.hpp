// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FxFactoryLicensing.hpp
	@brief The FxFactory licensing provider: license status, purchases, product pages, update
	       checks, and the support form through the FxFactory runtime.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripFxFactoryProvider` for OpenFX. FxFactory
	licenses OpenFX plug-ins in DaVinci Resolve 20 and later on macOS (Q-RESOLVE-036). The provider
	reaches FxFactory through `FxFactoryRuntime`, so the licensing logic runs and is tested without
	FxFactory. On the Mac the system runtime opens `FxFactory.framework` at run time with its own
	declarations of the framework's interface, so a build needs no FxFactory SDK and a machine
	without FxFactory reports the provider unavailable. The provider registers under `fxfactory`.
	A plug-in selects it with `licensing.provider` set to `fxfactory`; the product identifier is
	the FxFactory product UUID.
*/
#pragma once

#include <ofxgrip/core/LicensingSeam.hpp>
#include <ofxgrip/core/Plist.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The registry name of the FxFactory provider. */
inline constexpr std::string_view kFxFactoryProviderName = "fxfactory";
/*! The FxFactory package identifier the bundle's update security policy must allow. */
inline constexpr std::string_view kFxFactoryPackageId = "AZLNLGPTT3";
/*! The FxFactory application process the update security policy must allow. */
inline constexpr std::string_view kFxFactoryBundleProcess = "com.fxfactory.FxFactory";
/*! The FxFactory helper process the update security policy must allow. */
inline constexpr std::string_view kFxFactoryBundleProcessHelper = "com.fxfactory.FxFactory.helper";

/*! FxFactory's licensing status values. The first four equal `LicenseStatus`. */
inline constexpr unsigned kFxFactoryStatusInvalidUuid = 1;
inline constexpr unsigned kFxFactoryStatusUnlicensed = 2;
inline constexpr unsigned kFxFactoryStatusLicensed = 3;
/*! FxFactory's licensing action flags. */
inline constexpr unsigned kFxFactoryActionShow = 1u << 0;
inline constexpr unsigned kFxFactoryActionBuy = 1u << 1;

/*! A version as FxFactory states it. */
struct FxFactoryVersion {
	unsigned major{0};
	unsigned minor{0};
	unsigned patch{0};
	bool operator==(const FxFactoryVersion&) const = default;
	bool empty() const noexcept { return major == 0 && minor == 0 && patch == 0; }
	std::string toString() const;
};

/*! The product information FxFactory reports. */
struct FxFactoryProductInfo {
	std::string name;
	std::string latestVersion;
	std::string latestVersionRequiredOsVersion;
	std::string latestVersionRequiredFxFactoryVersion;
	bool discontinued{false};
	std::optional<double> priceUsd;
};

/*! What FxFactory's product update check reports. */
struct FxFactoryUpdateResponse {
	bool checkingEnabled{false};
	bool postponed{false};
	bool newVersionFound{false};
	std::string error;     /*!< The check's error description; empty for none. */
	std::optional<FxFactoryProductInfo> product;
};

/*! The FxFactory runtime, one method per entry point of FxFactory's licensing interface. The
    provider calls nothing else, so a fake runtime drives it end to end in a test. Methods take a
    product UUID as text. */
class FxFactoryRuntime {
public:
	virtual ~FxFactoryRuntime() = default;
	/*! Whether FxFactory is installed and its licensing interface resolved. */
	virtual bool installed() const = 0;
	/*! The installed FxFactory version; empty when absent. */
	virtual FxFactoryVersion version() const = 0;
	/*! The raw licensing status; 0 when FxFactory is absent. */
	virtual unsigned licensingStatus(std::string_view productUuid) = 0;
	/*! The raw licensing status for a product version, or none before FxFactory 9.0.6. */
	virtual std::optional<unsigned> licensingStatus(std::string_view productUuid, FxFactoryVersion version) = 0;
	/*! Whether a license for an earlier version can be upgraded; false before FxFactory 9.0.6. */
	virtual bool licenseIsUpgradable(std::string_view productUuid) = 0;
	/*! Fetches the product information. The handler runs once, on any thread. */
	virtual void productInfo(std::string_view productUuid, std::function<void(const std::optional<FxFactoryProductInfo>&, const std::string& error)> handler) = 0;
	/*! Starts reporting raw status changes for a product, replacing an earlier observation of it.
	    The handler may run on any thread. Returns false when FxFactory registers nothing. */
	virtual bool observeStatus(std::string_view productUuid, std::function<void(unsigned)> handler) = 0;
	virtual void stopObservingStatus(std::string_view productUuid) = 0;
	/*! Runs FxFactory's product update check. The handler runs on any thread, when FxFactory
	    answers. */
	virtual void showProductUpdates(std::string_view productUuid, std::string_view version, bool force, std::function<void(const FxFactoryUpdateResponse&)> handler) = 0;
	virtual bool updateCheckingEnabled(std::string_view productUuid) = 0;
	virtual void setUpdateCheckingEnabled(std::string_view productUuid, bool enabled) = 0;
	/*! Performs a mask of `kFxFactoryAction*` flags. */
	virtual bool performLicensingAction(unsigned actions, std::string_view productUuid) = 0;
	virtual bool contactFormAvailable() const = 0;
	/*! Shows FxFactory's contact form. An empty argument leaves FxFactory's default. */
	virtual bool showContactForm(std::string_view recipient, std::string_view subject, std::string_view message) = 0;
};

/*! The process's FxFactory runtime. On the Mac it opens `FxFactory.framework` once; elsewhere,
    and where FxFactory is not installed, it reports itself not installed. */
std::shared_ptr<FxFactoryRuntime> systemFxFactoryRuntime();

/*! The FxFactory provider. */
class FxFactoryLicensingProvider final : public LicensingProvider {
public:
	explicit FxFactoryLicensingProvider(std::shared_ptr<FxFactoryRuntime> runtime = systemFxFactoryRuntime());
	std::string name() const override { return std::string(kFxFactoryProviderName); }
	bool available() const override;
	bool reportsLapses() const noexcept override { return true; }
	LicenseStatus status(std::string_view productId) override;
	/*! The status for the major version. FxFactory before 9.0.6 licenses every version. */
	LicenseStatus statusForVersion(std::string_view productId, unsigned major) override;
	bool upgradeAvailable(std::string_view productId) override;
	void startObserving(std::string_view productId, LicenseStatusHandler handler) override;
	void stopObserving(std::string_view productId) override;
	std::uint32_t capabilities() const override;
	/*! A Licensed status's entitlement; none otherwise. */
	std::optional<LicenseEntitlement> entitlement(std::string_view productId) override;
	void fetchProductInfo(std::string_view productId, LicenseProductInfoHandler handler) override;
	/*! Opens FxFactory on the product's page and starts its purchase. */
	bool buy(std::string_view productId) override;
	bool showProduct(std::string_view productId) override;
	bool updateCheckingEnabled(std::string_view productId) override;
	void setUpdateCheckingEnabled(std::string_view productId, bool enabled) override;
	void checkForUpdates(std::string_view productId, std::string_view version, bool force, LicenseUpdateInfoHandler handler) override;
	bool showSupportForm(std::string_view subject, std::string_view message) override;
	/*! The problems in the bundle's `Contents/Info.plist` that keep FxFactory from updating it. */
	std::vector<std::string> hostConfigurationProblems(const std::filesystem::path& bundle) override;

	/*! The installed FxFactory version; empty when absent. */
	FxFactoryVersion fxFactoryVersion() const;
	/*! Shows FxFactory's contact form addressed to a recipient, which must be an
	    `@fxfactory.com` address when given. */
	bool showContactForm(std::string_view recipient, std::string_view subject, std::string_view message);
	const std::shared_ptr<FxFactoryRuntime>& runtime() const noexcept { return runtime_; }

	/*! FxFactory's status as a license status: the first four values map directly and any
	    other value reads Unknown. */
	static LicenseStatus statusFromFxFactory(unsigned status) noexcept;
	static LicenseProductInfo productInfoFrom(const FxFactoryProductInfo& info);
	static LicenseUpdateInfo updateInfoFrom(const FxFactoryUpdateResponse& response);
	/*! The update security policy problems in a bundle's Info.plist. FxFactory updates the
	    bundle in place, so `NSUpdateSecurityPolicy` must allow its package and its two
	    processes. The sandbox and library validation keys FxGrip also checks belong to the
	    host's process for an OpenFX plug-in, so they are not checked. */
	static std::vector<std::string> configurationProblems(const PlistValue& info);

private:
	std::shared_ptr<FxFactoryRuntime> runtime_;
};

OFXGRIP_NAMESPACE_END
