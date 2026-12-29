// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Licensing.hpp
	@brief The feature that licenses an effect through a store.

	Introduced in OfxGrip 0.5.0. The feature owns one provider and caches its status, so a render never
	waits on a store. A status that ends with time alone is asked for again after `recheck`. It puts the license state into every render snapshot, marks a frame by the status
	the frame was rendered under, and offers the store's actions in one menu.

	A provider is chosen by name: `static` (a status set in code), `trial` (a timed trial in the support
	folder), `file` (a signed license file), `fxfactory` (FxFactory, `FxFactoryLicensing.hpp`), and
	`storekit` (the Mac App Store through a wrapper app, `StoreKitLicensing.hpp`). The status, the
	entitlement, the provider interface, and the registry are in `LicensingSeam.hpp`. The instances of a
	plug-in share the provider.

	@code
	ofxgrip::LicensingSpec spec;
	spec.provider = "trial";
	context.add<ofxgrip::Licensing>(spec, ofxgrip::LicensedProduct{"com.example.glow", "Glow", {1, 2, 0}});
	@endcode

	The hidden toggle `ofxgrip_licensed` mirrors whether the product is licensed. The menu is the choice
	`ofxgrip_licensing`. A picked row runs, and the menu returns to the first row. The licensing rows of
	a `Debug` menu on the same effect force a status.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/LicensingSeam.hpp>
#include <ofxgrip/core/ParameterType.hpp>
#include <ofxgrip/ofx/features/LicensingSpec.hpp>
#include <ofxgrip/ofx/effect/RenderSnapshot.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Watermark.hpp>
#include <ofxgrip/ofx/components/Component.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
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

/*! The keys of the debug menu's licensing rows. */
inline constexpr std::string_view kDebugMenuKeyLicenseLicensed = "licenseLicensed";
inline constexpr std::string_view kDebugMenuKeyLicenseTrial = "licenseTrial";
inline constexpr std::string_view kDebugMenuKeyLicenseUnlicensed = "licenseUnlicensed";
inline constexpr std::string_view kDebugMenuKeyLicenseClear = "licenseClear";

/*! What a license is for. */
struct LicensedProduct {
	std::string id;    /*!< The product where `LicensingSpec::productId` is empty. */
	std::string name;  /*!< The text of a watermark that has none of its own. */
	Version version;   /*!< This build, where `LicensingSpec::productVersion` is empty. */
};

/*! The provider a declaration names, or null. It can show its files in the user's file browser. */
std::shared_ptr<LicensingProvider> createLicensingProvider(const LicensingSpec& spec);

/*! Gives a provider that keeps files a folder, where it has none yet. Null and other providers stay as they
    are. */
void supplyLicensingDirectory(LicensingProvider* provider, const std::filesystem::path& directory);

class Licensing : public Component {
public:
	/*! The state key of the cached entitlement. */
	static constexpr std::string_view kPersistenceKey = "ofxgrip.license";
	/*! The snapshot extra that carries the entitlement. */
	static constexpr std::string_view kSnapshotKey = "ofxgrip.license";
	static constexpr const char* kStatusParamName = "ofxgrip_licensed";
	static constexpr const char* kMenuParamName = "ofxgrip_licensing";
	/*! Before the debug menu, which returns to its first row after a change. */
	static constexpr int kPriority = -16;

	/*! Without a provider, the instances share one that the registry creates from the spec. */
	Licensing(LicensingSpec spec, LicensedProduct product, std::shared_ptr<LicensingProvider> provider = nullptr);
	~Licensing() override;

	/*! How long an answer holds that ends with time alone: a trial, an offline grace period, or a license
	    with an end. A provider that reports such an end itself is not asked again. */
	std::chrono::steady_clock::duration recheck{std::chrono::minutes(1)};

	int priority() const noexcept override { return kPriority; }
	void describe(ContextDescriptor& context) override;
	Error created(ImageEffect& effect) override;
	void destroyed(ImageEffect& effect) noexcept override;
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override;
	Error flush(ImageEffect& effect) override;
	void buildSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder) override;
	std::optional<WatermarkConfiguration> watermark(ImageEffect& effect, const RenderSnapshot& snapshot) override;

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
	    thread and does not run once the instance is gone. */
	void checkForUpdates(bool force, LicenseUpdateInfoHandler handler);
	/*! Shows the store's support form, prefilled. */
	bool showSupportForm(std::string_view subject = {}, std::string_view message = {});
	/*! Fetches the store's product information. The handler may run on any thread and does not
	    run once the instance is gone. */
	void fetchProductInfo(LicenseProductInfoHandler handler);
	/*! Whether the store checks for updates of the product. */
	bool updateCheckingEnabled() const;
	void setUpdateCheckingEnabled(bool enabled);
	/*! The bundle configuration problems that would keep the store from working, for the
	    plug-in's own bundle. */
	std::vector<std::string> hostConfigurationProblems() const;
	/*! Runs the action of a menu row by key. */
	void activate(std::string_view rowKey);

	/*! The status changes seen so far, for tests. */
	int statusChanges() const noexcept { return changes_; }

	/*! The rows of the menu: the title, the actions the provider has, and the refresh. */
	static std::vector<ChoiceOption> rows(const LicensingSpec& spec, const LicensingProvider* provider);

protected:
	/*! The rows of the declared menu. */
	std::vector<ChoiceOption> rows_;

private:
	void applyStatus(LicenseStatus raw, bool fromProvider);
	/*! Takes a status without a call to the host. An answer to a question states the number of answers
	    from before it, and an answer that came meanwhile is newer. Returns whether the status changed. */
	bool take(LicenseStatus raw, std::optional<unsigned> answersBefore = std::nullopt);
	/*! Asks the provider again when the status can have ended with time. Safe in a render. */
	void recheckLapse();
	/*! Shows a status that a render took to the host: the saved entitlement and the toggle. */
	void showStatus();
	/*! Saves the entitlement and sets the toggle, after a change of the status. */
	void saveStatus(bool fromProvider);
	LicenseStatus gatedStatus(LicenseStatus raw) const;
	void writeToggle();
	void stopObserving();

	/*! What a callback from the provider's thread reaches the feature through. The end of the
	    instance clears it, so a late callback does nothing. */
	struct Liveness {
		std::mutex mutex;
		Licensing* feature{nullptr};
	};

	LicensingSpec spec_;
	LicensedProduct product_;
	std::shared_ptr<LicensingProvider> provider_;
	std::shared_ptr<Liveness> liveness_;
	std::uint64_t observation_{0};
	std::string productId_;
	std::string productVersion_;
	unsigned licensedMajor_{0};
	std::int64_t releaseDate_{0};
	ImageEffect* effect_{nullptr};
	mutable std::mutex mutex_;
	LicenseStatus raw_{LicenseStatus::Unknown};
	LicenseStatus status_{LicenseStatus::Unknown};
	std::optional<LicenseStatus> debugOverride_;
	std::optional<LicenseEntitlement> entitlement_;
	bool upgrade_{false};
	unsigned answers_{0};
	std::chrono::steady_clock::time_point asked_{};
	/*! A render took a status, and the host does not show it yet. */
	bool unshown_{false};
	int changes_{0};
};

OFXGRIP_NAMESPACE_END
