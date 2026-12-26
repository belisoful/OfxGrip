// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Licensing.hpp
	@brief The licensing of an effect: the manifest declaration's parameters and the extension that
	       drives an instance's licensing over a provider.

	Introduced in OfxGrip 0.4.0. This is FxGrip's `FxGripLicensing` in C++
	(`Research/Comparison.md` §3.14). The extension owns one provider, caches the status so a
	render never waits on a store, puts the license state in every render snapshot, watermarks a
	frame by status after the render, and presents the store's actions through one momentary menu.
	The status, the entitlement, the provider interface, and the registry are in
	`LicensingSeam.hpp`. A plug-in selects a provider by name in its manifest's `licensing`
	declaration. The built-ins are `static` (a status set in code), `trial` (a timed trial in the
	support folder), `file` (a signed license file), `fxfactory` (FxFactory,
	`FxFactoryLicensing.hpp`), and `storekit` (the Mac App Store through a wrapper app,
	`StoreKitLicensing.hpp`).
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Extension.hpp>
#include <ofxgrip/core/LicensingSeam.hpp>
#include <ofxgrip/core/Manifest.hpp>
#include <ofxgrip/core/RenderSnapshot.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>
#include <ofxgrip/core/Watermark.hpp>

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The snapshot's license state for a status. */
LicenseState licenseStateFor(LicenseStatus status) noexcept;

/*! The rows of the licensing menu, by stable key. */
inline constexpr std::string_view kLicensingMenuKeyStatus = "status";
inline constexpr std::string_view kLicensingMenuKeyBuy = "buy";
inline constexpr std::string_view kLicensingMenuKeyShowProduct = "showProduct";
inline constexpr std::string_view kLicensingMenuKeyEnterLicense = "enterLicense";
inline constexpr std::string_view kLicensingMenuKeyDeactivate = "deactivate";
inline constexpr std::string_view kLicensingMenuKeyCheckUpdates = "checkUpdates";
inline constexpr std::string_view kLicensingMenuKeyRefresh = "refresh";

/*! The keys of the debug menu's licensing rows. Introduced in OfxGrip 0.4.0. */
inline constexpr std::string_view kDebugMenuKeyLicenseLicensed = "licenseLicensed";
inline constexpr std::string_view kDebugMenuKeyLicenseTrial = "licenseTrial";
inline constexpr std::string_view kDebugMenuKeyLicenseUnlicensed = "licenseUnlicensed";
inline constexpr std::string_view kDebugMenuKeyLicenseClear = "licenseClear";

/*! The hidden toggle that mirrors whether the product is licensed. Carries no state. */
ParameterSpec licenseStatusParameter(ParameterId id, std::string key);
/*! The momentary menu of the store's actions the provider implements. Row 0 is the title. */
ParameterSpec licensingMenuParameter(const LicensingSpec& spec, const LicensingProvider* provider, ParameterId id, std::string key);

/*! The extension. Loaded by the effect when the manifest declares a provider. */
class LicensingExtension final : public Extension {
public:
	/*! The persistence key of the cached entitlement. */
	static constexpr std::string_view kPersistenceKey = "ofxgrip.license";
	/*! The snapshot extra that carries the entitlement. */
	static constexpr std::string_view kSnapshotKey = "ofxgrip.license";

	/*! `debugMenuParameter` names the debug menu whose licensing rows force a status, or
	    `kParameterIdNone` when a release build offers none. */
	LicensingExtension(std::shared_ptr<LicensingProvider> provider, LicensingSpec spec, ParameterId statusParameter, ParameterId menuParameter, ParameterId debugMenuParameter = kParameterIdNone);
	~LicensingExtension() override;
	LicensingExtension(const LicensingExtension&) = delete;
	LicensingExtension& operator=(const LicensingExtension&) = delete;
	std::string name() const override { return "Licensing"; }
	std::vector<EventId> interests() const override;
	int priority(EventId id) const override;
	bool load(EffectHost& host, int index) override;
	void handle(Event& event) override;

	const LicensingSpec& spec() const noexcept { return spec_; }
	LicensingProvider* provider() const noexcept { return provider_.get(); }
	const std::string& productId() const noexcept { return productId_; }
	const std::string& productVersion() const noexcept { return productVersion_; }
	/*! The cached status, after the version gate and the update window. */
	LicenseStatus status() const;
	bool isLicensed() const { return licenseStatusUnlocks(status()); }
	/*! Whether the holder is licensed for an earlier version only, or the update window closed
	    before this release. */
	bool upgradeAvailable() const;
	std::optional<LicenseEntitlement> entitlement() const;
	/*! Re-reads the provider's status and applies it. */
	void refresh();
	/*! The watermark a frame rendered under a status carries, or none. */
	std::optional<WatermarkConfiguration> watermarkFor(LicenseStatus status) const;
	/*! The watermark for the state a render snapshot carries: none when licensed, the trial mark
	    for a trial, the unlicensed mark otherwise. */
	std::optional<WatermarkConfiguration> watermarkFor(LicenseState state) const;
	/*! Forces a status, for debug builds. `Unknown` clears the override. */
	void setDebugStatus(LicenseStatus status);

	/*! The store's actions. Each returns whether the provider took it. */
	bool buy();
	bool showProduct();
	bool showLicenseEntry();
	void deactivate();
	void checkForUpdates(bool force = false);
	/*! Checks for updates and passes the provider's answer to the handler, which may run on any
	    thread and does not run once the instance is gone. Introduced in OfxGrip 0.5.0. */
	void checkForUpdates(bool force, LicenseUpdateInfoHandler handler);
	/*! Shows the store's support form, prefilled. Introduced in OfxGrip 0.5.0. */
	bool showSupportForm(std::string_view subject = {}, std::string_view message = {});
	/*! Fetches the store's product information. The handler may run on any thread and does not
	    run once the instance is gone. Introduced in OfxGrip 0.5.0. */
	void fetchProductInfo(LicenseProductInfoHandler handler);
	/*! Whether the store checks for updates of the product. Introduced in OfxGrip 0.5.0. */
	bool updateCheckingEnabled() const;
	void setUpdateCheckingEnabled(bool enabled);
	/*! The bundle configuration problems that would keep the store from working, for the
	    plug-in's own bundle. Introduced in OfxGrip 0.5.0. */
	std::vector<std::string> hostConfigurationProblems() const;
	/*! Runs the action of a menu row by key. */
	void activate(std::string_view rowKey);

	/*! The status changes seen so far, for tests. */
	int statusChanges() const noexcept { return changes_; }

private:
	void applyStatus(LicenseStatus raw, bool fromProvider);
	LicenseStatus gatedStatus(LicenseStatus raw) const;
	void writeToggle();

	/*! What a callback from the provider's thread reaches the extension through; the destructor
	    clears it, so a late callback does nothing. */
	struct Liveness {
		std::mutex mutex;
		LicensingExtension* extension{nullptr};
	};

	void stopObserving();

	std::shared_ptr<LicensingProvider> provider_;
	std::shared_ptr<Liveness> liveness_;
	std::uint64_t observation_{0};
	LicensingSpec spec_;
	ParameterId statusParameter_;
	ParameterId menuParameter_;
	ParameterId debugMenuParameter_;
	std::string productId_;
	std::string productVersion_;
	unsigned licensedMajor_{0};
	std::int64_t releaseDate_{0};
	mutable std::mutex mutex_;
	LicenseStatus raw_{LicenseStatus::Unknown};
	LicenseStatus status_{LicenseStatus::Unknown};
	std::optional<LicenseStatus> debugOverride_;
	std::optional<LicenseEntitlement> entitlement_;
	bool upgrade_{false};
	int changes_{0};
};

OFXGRIP_NAMESPACE_END
