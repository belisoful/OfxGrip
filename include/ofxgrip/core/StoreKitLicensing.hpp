// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  StoreKitLicensing.hpp
	@brief The Mac App Store licensing provider: the entitlement records a wrapper app writes,
	       and the provider that reads them and opens the app for a purchase.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripStoreKitProvider` for OpenFX. StoreKit runs
	only in an app sold through the App Store, so the wrapper app owns every StoreKit call: it
	verifies the transactions and writes one record per product into its App Group container. The
	wrapper app is FxGrip's `FxGripStoreKitStore`. The provider reads the same records file,
	watches it, and opens the wrapper app with the same `fxgripstorekit:` URLs. The App Store sells
	Final Cut Pro products this way. An App Store app cannot install an OpenFX bundle into the
	host's plug-in folder, so an OpenFX product sells through FxFactory or the signed file provider.

	A record counts only when its signed transaction checks out (`StoreKitTransaction.hpp`) and
	names the wrapper app's bundle identifier and the record's product. The purchase, expiry,
	revocation, and trial come from the signed transaction. The renewal state comes from the
	record, and a billing grace period lasts at most `kStoreKitGraceLimitSeconds` past the signed
	expiry.

	An OpenFX plug-in runs inside the host's process, which holds no App Group entitlement, so the
	manifest names the group and the app:
	- `appGroup` → the records file `~/Library/Group Containers/<appGroup>/Library/Application
	  Support/FxGripStoreKit/entitlements.plist`.
	- `application` → the wrapper app's bundle identifier or path, which the provider opens.
	- `bundleId` → the bundle identifier the transactions must name; defaults to `application`
	  when that is a bundle identifier.
	- `verifySignature` → false accepts records without checking them, for Xcode's local StoreKit
	  testing, whose transactions Xcode signs.
	- `path` → an explicit records file, which replaces `appGroup`.
	- `now` → an ISO 8601 time that fixes the clock, for tests.
	The provider registers under `storekit`.
*/
#pragma once

#include <ofxgrip/core/FolderWatcher.hpp>
#include <ofxgrip/core/LicensingSeam.hpp>
#include <ofxgrip/core/Plist.hpp>
#include <ofxgrip/core/StoreKitTransaction.hpp>

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The registry name of the StoreKit provider. */
inline constexpr std::string_view kStoreKitProviderName = "storekit";
/*! The URL scheme the wrapper app declares. */
inline constexpr std::string_view kStoreKitUrlScheme = "fxgripstorekit";
/*! A record verified longer ago than this starts a background refresh when observation begins. */
inline constexpr std::int64_t kStoreKitRefreshSeconds = 24 * 60 * 60;
/*! The App Store's longest billing grace period. A lapsed subscription reads OfflineGrace for at
    most this long past its signed expiry. */
inline constexpr std::int64_t kStoreKitGraceLimitSeconds = 28 * 24 * 60 * 60;

/*! An action the wrapper app performs for the plug-in. */
enum class StoreKitAction : std::uint8_t {
	Buy = 0,    /*!< Starts the purchase of a product. */
	Show,       /*!< Shows the product's App Store page or subscription management. */
	Refresh,    /*!< Re-verifies the entitlements and rewrites the records, without activating. */
	Restore,    /*!< Restores purchases. */
};
std::string_view toString(StoreKitAction action) noexcept;
/*! The URL that carries an action and a product to the wrapper app:
    `fxgripstorekit://<action>?product=<productId>`. */
std::string storeKitActionUrl(StoreKitAction action, std::string_view productId);

/*! One product's verified App Store entitlement, as the wrapper app recorded it. Times are
    seconds since the Unix epoch; 0 means none. */
struct StoreKitEntitlementRecord {
	std::string productId;
	std::string originalTransactionId;
	LicenseKind kind{LicenseKind::Perpetual};
	bool isTrial{false};
	std::int64_t purchaseDate{0};
	std::int64_t expiresAt{0};
	std::int64_t revokedAt{0};
	bool willRenew{false};
	bool inBillingRetry{false};
	bool inGracePeriod{false};
	std::int64_t verifiedAt{0};
	std::string jws;     /*!< The signed transaction the provider checks. */
	bool operator==(const StoreKitEntitlementRecord&) const = default;

	/*! The status the record supports at a moment:
	    - a revocation → Revoked;
	    - no expiry → Trial inside the introductory trial, Licensed otherwise;
	    - an expiry not yet reached → Trial or Licensed;
	    - a lapsed expiry → OfflineGrace inside the billing grace period, Expired otherwise. */
	LicenseStatus status(std::int64_t now) const noexcept;
	LicenseEntitlement entitlement(std::int64_t now) const;
	/*! The record as the wrapper app's property list encodes it. */
	PlistValue toPlist() const;
	/*! Reads a record. Returns false without a product identifier. */
	static bool fromPlist(const PlistValue& plist, StoreKitEntitlementRecord& out);
};

/*! The records file, a property list keyed by product identifier. */
class StoreKitEntitlementStore {
public:
	explicit StoreKitEntitlementStore(std::filesystem::path file) : file_(std::move(file)) {}
	const std::filesystem::path& file() const noexcept { return file_; }
	/*! Every record. An unreadable or absent file reads empty. */
	std::map<std::string, StoreKitEntitlementRecord> records() const;
	std::optional<StoreKitEntitlementRecord> record(std::string_view productId) const;
	/*! Replaces every record, writing the file atomically. The wrapper app writes the real file;
	    this serves tests and tools. */
	Error save(const std::map<std::string, StoreKitEntitlementRecord>& records) const;
	/*! The records file in an App Group container, or empty off the Mac. */
	static std::filesystem::path groupContainerFile(std::string_view appGroup);

private:
	std::filesystem::path file_;
};

/*! How the provider trusts the records. */
struct StoreKitTrust {
	std::string bundleId;          /*!< The wrapper app's bundle identifier the transactions name. */
	std::vector<Bytes> anchors;    /*!< DER anchors; empty means Apple Root CA - G3. */
	bool requireSignature{true};   /*!< False accepts a record without checking its transaction. */
};

/*! Opens the wrapper app with an action for a product. Returns false when no app opens. */
using StoreKitLauncher = std::function<bool(StoreKitAction action, std::string_view productId)>;
/*! A launcher that opens an application by bundle identifier, or by path when the text starts
    with `/`. A refresh opens it without activating it. Empty off the Mac. */
StoreKitLauncher storeKitApplicationLauncher(std::string application);

/*! The StoreKit provider. It implements no update checking, because the App Store updates the
    app, and no license entry, because App Store products sell through in-app purchase only. */
class StoreKitLicensingProvider final : public LicensingProvider {
public:
	explicit StoreKitLicensingProvider(const LicensingSettings& settings = {});
	/*! A provider over an explicit records file and launcher, for tests. */
	StoreKitLicensingProvider(std::filesystem::path recordsFile, StoreKitLauncher launcher, std::int64_t fixedNow = 0, StoreKitTrust trust = {});
	~StoreKitLicensingProvider() override;

	std::string name() const override { return std::string(kStoreKitProviderName); }
	/*! Whether the provider has a records file to read. */
	bool available() const override;
	LicenseStatus status(std::string_view productId) override;
	/*! Watches the records file and reports each write. The first observation of a product
	    opens the wrapper app in the background when the product's record is older than a day or
	    absent. */
	void startObserving(std::string_view productId, LicenseStatusHandler handler) override;
	void stopObserving(std::string_view productId) override;
	std::uint32_t capabilities() const override;
	/*! The record's entitlement while it unlocks; none otherwise. */
	std::optional<LicenseEntitlement> entitlement(std::string_view productId) override;
	bool buy(std::string_view productId) override;
	bool showProduct(std::string_view productId) override;
	/*! The missing `appGroup`, `application`, and `bundleId` settings. */
	std::vector<std::string> hostConfigurationProblems(const std::filesystem::path& bundle) override;

	/*! Opens the wrapper app to restore purchases. */
	bool restorePurchases(std::string_view productId);
	const std::optional<StoreKitEntitlementStore>& store() const noexcept { return store_; }
	/*! Re-reads a product's record and reports its status to the observer. */
	void reload(std::string_view productId);
	/*! The record that counts for a product: checked, with the signed fields in place. None
	    when the product has no record or its record fails the check. */
	std::optional<StoreKitEntitlementRecord> trustedRecord(std::string_view productId, Error* problem = nullptr);
	const StoreKitTrust& trust() const noexcept { return trust_; }

private:
	std::int64_t now() const;
	bool launch(StoreKitAction action, std::string_view productId);
	void refreshIfStale(const std::string& productId);

	std::optional<StoreKitEntitlementStore> store_;
	StoreKitLauncher launcher_;
	std::string appGroup_;
	std::string application_;
	std::int64_t fixedNow_{0};
	StoreKitTrust trust_;
	std::mutex mutex_;
	std::map<std::string, std::pair<Error, StoreKitTransaction>> checked_;
	std::map<std::string, LicenseStatusHandler> observers_;
	std::set<std::string> refreshed_;
	std::unique_ptr<FolderWatch> watch_;
};

OFXGRIP_NAMESPACE_END
