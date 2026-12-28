// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/LicensingProviders.hpp>
#include <ofxgrip/core/StoreKitLicensing.hpp>
#include <ofxgrip/core/StoreProviders.hpp>

#include "StoreKitFixtures.hpp"

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

using namespace ofxgrip;

namespace {

// Written by Swift's PropertyListEncoder from FxGrip's FxGripStoreKitEntitlementRecord coding keys.
constexpr const char* kWrapperAppRecords = R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>com.example.forge.monthly</key>
	<dict>
		<key>expiresAt</key>
		<date>2026-12-31T00:00:00Z</date>
		<key>inBillingRetry</key>
		<false/>
		<key>inGracePeriod</key>
		<true/>
		<key>isTrial</key>
		<true/>
		<key>kind</key>
		<integer>1</integer>
		<key>originalTransactionID</key>
		<string>2000000987654321</string>
		<key>productID</key>
		<string>com.example.forge.monthly</string>
		<key>purchaseDate</key>
		<date>2026-12-01T00:00:00Z</date>
		<key>verifiedAt</key>
		<date>2026-12-22T12:00:00Z</date>
		<key>willRenew</key>
		<true/>
	</dict>
	<key>com.example.forge.pro</key>
	<dict>
		<key>inBillingRetry</key>
		<false/>
		<key>inGracePeriod</key>
		<false/>
		<key>isTrial</key>
		<false/>
		<key>jws</key>
		<string>eyJhbGciOiJFUzI1NiJ9.e30.sig</string>
		<key>kind</key>
		<integer>0</integer>
		<key>originalTransactionID</key>
		<string>2000000123456789</string>
		<key>productID</key>
		<string>com.example.forge.pro</string>
		<key>purchaseDate</key>
		<date>2026-11-01T09:30:00Z</date>
		<key>verifiedAt</key>
		<date>2026-12-20T08:00:00Z</date>
		<key>willRenew</key>
		<false/>
	</dict>
</dict>
</plist>
)";

std::int64_t at(const char* iso)
{
	std::int64_t seconds = 0;
	EXPECT_TRUE(parseIso8601(iso, seconds)) << iso;
	return seconds;
}

std::filesystem::path recordsFile()
{
	static int counter = 0;
	const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("ofxgrip-storekit-" + ofxgrip::testing::currentTestTag() + "-" + std::to_string(++counter));
	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
	std::filesystem::create_directories(dir / "FxGripStoreKit");
	return dir / "FxGripStoreKit" / "entitlements.plist";
}

void writeText(const std::filesystem::path& file, const char* text)
{
	std::ofstream out(file, std::ios::binary | std::ios::trunc);
	out << text;
}

StoreKitTrust unsignedRecords()
{
	StoreKitTrust trust;
	trust.requireSignature = false;
	return trust;
}

[[maybe_unused]] StoreKitTrust signedThrough(const char* root)
{
	StoreKitTrust trust;
	trust.bundleId = ofxgrip::testing::storekit::kBundleId;
	Bytes der;
	EXPECT_TRUE(base64Decode(root, der));
	trust.anchors.push_back(std::move(der));
	return trust;
}

/*! A record that claims more than its signed transaction says. */
[[maybe_unused]] StoreKitEntitlementRecord claiming(const char* productId, const char* jws)
{
	StoreKitEntitlementRecord record;
	record.productId = productId;
	record.originalTransactionId = "forged";
	record.kind = LicenseKind::Perpetual;
	record.expiresAt = 0;
	record.verifiedAt = at("2026-12-22T00:00:00Z");
	record.jws = jws;
	return record;
}

/*! Records each launch. */
struct Launches {
	std::vector<std::pair<StoreKitAction, std::string>> calls;
	StoreKitLauncher launcher()
	{
		return [this](StoreKitAction action, std::string_view product) {
			calls.emplace_back(action, std::string(product));
			return true;
		};
	}
};

}  // namespace

TEST(StoreKitLicensing, ReadsTheRecordsTheWrapperAppWrites)
{
	const std::filesystem::path file = recordsFile();
	writeText(file, kWrapperAppRecords);
	const std::map<std::string, StoreKitEntitlementRecord> records = StoreKitEntitlementStore(file).records();
	ASSERT_EQ(records.size(), 2u);
	const StoreKitEntitlementRecord& pro = records.at("com.example.forge.pro");
	EXPECT_EQ(pro.productId, "com.example.forge.pro");
	EXPECT_EQ(pro.originalTransactionId, "2000000123456789");
	EXPECT_EQ(pro.kind, LicenseKind::Perpetual);
	EXPECT_FALSE(pro.isTrial);
	EXPECT_EQ(pro.purchaseDate, at("2026-11-01T09:30:00Z"));
	EXPECT_EQ(pro.expiresAt, 0);
	EXPECT_EQ(pro.verifiedAt, at("2026-12-20T08:00:00Z"));
	EXPECT_EQ(pro.jws, "eyJhbGciOiJFUzI1NiJ9.e30.sig");
	const StoreKitEntitlementRecord& monthly = records.at("com.example.forge.monthly");
	EXPECT_EQ(monthly.kind, LicenseKind::Subscription);
	EXPECT_TRUE(monthly.isTrial);
	EXPECT_TRUE(monthly.willRenew);
	EXPECT_TRUE(monthly.inGracePeriod);
	EXPECT_EQ(monthly.expiresAt, at("2026-12-31T00:00:00Z"));
}

TEST(StoreKitLicensing, DerivesTheStatusAsTheWrapperAppDoes)
{
	StoreKitEntitlementRecord record;
	record.productId = "p";
	const std::int64_t now = at("2026-12-23T00:00:00Z");
	EXPECT_EQ(record.status(now), LicenseStatus::Licensed);
	record.isTrial = true;
	EXPECT_EQ(record.status(now), LicenseStatus::Trial);
	record.isTrial = false;
	record.expiresAt = at("2026-12-31T00:00:00Z");
	EXPECT_EQ(record.status(now), LicenseStatus::Licensed);
	record.expiresAt = at("2026-12-01T00:00:00Z");
	EXPECT_EQ(record.status(now), LicenseStatus::Expired);
	record.inGracePeriod = true;
	EXPECT_EQ(record.status(now), LicenseStatus::OfflineGrace);
	record.revokedAt = at("2026-12-02T00:00:00Z");
	EXPECT_EQ(record.status(now), LicenseStatus::Revoked);
}

TEST(StoreKitLicensing, WritesRecordsItReadsBack)
{
	const std::filesystem::path file = recordsFile();
	StoreKitEntitlementRecord record;
	record.productId = "com.example.forge.yearly";
	record.originalTransactionId = "42";
	record.kind = LicenseKind::Subscription;
	record.purchaseDate = at("2026-01-01T00:00:00Z");
	record.expiresAt = at("2027-01-01T00:00:00Z");
	record.willRenew = true;
	record.inBillingRetry = true;
	record.verifiedAt = at("2026-12-23T10:00:00Z");
	StoreKitEntitlementStore store(file);
	ASSERT_TRUE(store.save({{record.productId, record}}).ok());
	const std::optional<StoreKitEntitlementRecord> read = store.record(record.productId);
	ASSERT_TRUE(read.has_value());
	EXPECT_EQ(*read, record);
	EXPECT_FALSE(store.record("absent").has_value());
	EXPECT_TRUE(StoreKitEntitlementStore(file.parent_path() / "missing.plist").records().empty());
}

TEST(StoreKitLicensing, TheProviderAnswersFromTheRecords)
{
	const std::filesystem::path file = recordsFile();
	writeText(file, kWrapperAppRecords);
	Launches launches;
	StoreKitLicensingProvider provider(file, launches.launcher(), at("2027-01-15T00:00:00Z"), unsignedRecords());
	EXPECT_EQ(provider.name(), "storekit");
	EXPECT_TRUE(provider.available());
	EXPECT_EQ(provider.status("com.example.forge.pro"), LicenseStatus::Licensed);
	// Lapsed, inside the billing grace period.
	EXPECT_EQ(provider.status("com.example.forge.monthly"), LicenseStatus::OfflineGrace);
	EXPECT_EQ(provider.status("com.example.forge.other"), LicenseStatus::Unlicensed);

	const std::optional<LicenseEntitlement> entitlement = provider.entitlement("com.example.forge.pro");
	ASSERT_TRUE(entitlement.has_value());
	EXPECT_EQ(entitlement->providerName, "storekit");
	EXPECT_EQ(entitlement->activationId, "2000000123456789");
	EXPECT_EQ(entitlement->issuedAt, at("2026-11-01T09:30:00Z"));
	EXPECT_FALSE(provider.entitlement("com.example.forge.other").has_value());

	EXPECT_TRUE(provider.has(LicensingCapability::Entitlement));
	EXPECT_TRUE(provider.has(LicensingCapability::Buy));
	EXPECT_TRUE(provider.has(LicensingCapability::ShowProduct));
	EXPECT_FALSE(provider.has(LicensingCapability::UpdateChecking));
	EXPECT_FALSE(provider.has(LicensingCapability::LicenseEntry));
	EXPECT_TRUE(provider.buy("com.example.forge.pro"));
	EXPECT_TRUE(provider.showProduct("com.example.forge.pro"));
	EXPECT_TRUE(provider.restorePurchases("com.example.forge.pro"));
	ASSERT_EQ(launches.calls.size(), 3u);
	EXPECT_EQ(launches.calls[0].first, StoreKitAction::Buy);
	EXPECT_EQ(launches.calls[1].first, StoreKitAction::Show);
	EXPECT_EQ(launches.calls[2].first, StoreKitAction::Restore);
	EXPECT_EQ(launches.calls[0].second, "com.example.forge.pro");
	EXPECT_TRUE(provider.hostConfigurationProblems({}).empty());
}

TEST(StoreKitLicensing, WithoutARecordsFileItIsUnavailable)
{
	StoreKitLicensingProvider provider(std::filesystem::path{}, StoreKitLauncher{});
	EXPECT_FALSE(provider.available());
	EXPECT_EQ(provider.status("p"), LicenseStatus::Unknown);
	EXPECT_FALSE(provider.has(LicensingCapability::Buy));
	EXPECT_FALSE(provider.buy("p"));
	EXPECT_EQ(provider.hostConfigurationProblems({}).size(), 3u);
}

TEST(StoreKitLicensing, AStaleRecordStartsOneBackgroundRefresh)
{
	const std::filesystem::path file = recordsFile();
	writeText(file, kWrapperAppRecords);
	Launches launches;
	// The pro record was verified on 2026-12-20, more than a day before this clock.
	StoreKitLicensingProvider provider(file, launches.launcher(), at("2026-12-23T00:00:00Z"));
	provider.startObserving("com.example.forge.pro", [](LicenseStatus) {});
	provider.startObserving("com.example.forge.monthly", [](LicenseStatus) {});
	provider.startObserving("com.example.forge.pro", [](LicenseStatus) {});
	ASSERT_EQ(launches.calls.size(), 1u);
	EXPECT_EQ(launches.calls[0].first, StoreKitAction::Refresh);
	EXPECT_EQ(launches.calls[0].second, "com.example.forge.pro");
	provider.stopObserving("com.example.forge.pro");
	provider.stopObserving("com.example.forge.monthly");
}

TEST(StoreKitLicensing, ReportsTheStatusWhenTheWrapperAppRewritesTheRecords)
{
	const std::filesystem::path file = recordsFile();
	StoreKitLicensingProvider provider(file, StoreKitLauncher{}, at("2026-12-23T00:00:00Z"), unsignedRecords());
	std::atomic<int> licensed{0};
	provider.startObserving("com.example.forge.pro", [&licensed](LicenseStatus status) {
		if (status == LicenseStatus::Licensed) {
			++licensed;
		}
	});
	std::this_thread::sleep_for(std::chrono::milliseconds(300));
	writeText(file.parent_path() / "entitlements.plist.tmp", kWrapperAppRecords);
	std::filesystem::rename(file.parent_path() / "entitlements.plist.tmp", file);
	for (int i = 0; i < 150 && licensed.load() == 0; ++i) {
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	}
	EXPECT_GT(licensed.load(), 0);
	provider.stopObserving("com.example.forge.pro");
}

TEST(StoreKitLicensing, BuildsTheWrapperAppUrls)
{
	EXPECT_EQ(storeKitActionUrl(StoreKitAction::Buy, "com.example.forge.pro"), "fxgripstorekit://buy?product=com.example.forge.pro");
	EXPECT_EQ(storeKitActionUrl(StoreKitAction::Refresh, "a b&c"), "fxgripstorekit://refresh?product=a%20b%26c");
	EXPECT_EQ(toString(StoreKitAction::Show), "show");
	EXPECT_EQ(toString(StoreKitAction::Restore), "restore");
}

TEST(StoreKitLicensing, TheRegistryCreatesItFromTheSettings)
{
	registerStoreLicensingProviders();
	const std::filesystem::path file = recordsFile();
	writeText(file, kWrapperAppRecords);
	LicensingSettings settings;
	settings["path"] = Value(file.string());
	settings["now"] = Value("2026-12-23T00:00:00Z");
	settings["application"] = Value("com.example.forge");
	auto signedProvider = std::dynamic_pointer_cast<StoreKitLicensingProvider>(LicensingProviders::create("storekit", settings));
	ASSERT_NE(signedProvider, nullptr);
	EXPECT_EQ(signedProvider->trust().bundleId, "com.example.forge");
	EXPECT_TRUE(signedProvider->trust().requireSignature);
	// The fixture records carry no signed transaction.
	EXPECT_EQ(signedProvider->status("com.example.forge.monthly"), LicenseStatus::Unlicensed);

	settings["verifySignature"] = Value(false);
	settings["bundleId"] = Value("com.example.other");
	const std::shared_ptr<LicensingProvider> provider = LicensingProviders::create("storekit", settings);
	ASSERT_NE(provider, nullptr);
	EXPECT_TRUE(provider->available());
	EXPECT_EQ(dynamic_cast<StoreKitLicensingProvider&>(*provider).trust().bundleId, "com.example.other");
	EXPECT_EQ(provider->status("com.example.forge.monthly"), LicenseStatus::Trial);
#if defined(__APPLE__)
	LicensingSettings group;
	group["appGroup"] = Value("ABCDE12345.com.example.forge");
	auto grouped = std::dynamic_pointer_cast<StoreKitLicensingProvider>(LicensingProviders::create("storekit", group));
	ASSERT_NE(grouped, nullptr);
	ASSERT_TRUE(grouped->store().has_value());
	const std::string path = grouped->store()->file().generic_string();
	EXPECT_NE(path.find("/Library/Group Containers/ABCDE12345.com.example.forge/Library/Application Support/FxGripStoreKit/entitlements.plist"), std::string::npos);
#endif
}

TEST(StoreKitLicensing, ASignedTransactionDecidesTheStatus)
{
#if defined(__APPLE__)
	namespace fixtures = ofxgrip::testing::storekit;
	const std::filesystem::path file = recordsFile();
	StoreKitEntitlementRecord monthly = claiming("com.example.forge.monthly", fixtures::kMonthly);
	monthly.expiresAt = at("2030-01-01T00:00:00Z");
	monthly.inGracePeriod = true;
	ASSERT_TRUE(StoreKitEntitlementStore(file).save({{"com.example.forge.pro", claiming("com.example.forge.pro", fixtures::kPerpetual)}, {"com.example.forge.monthly", monthly}}).ok());

	StoreKitLicensingProvider early(file, StoreKitLauncher{}, at("2026-12-23T00:00:00Z"), signedThrough(fixtures::kTestRoot));
	EXPECT_EQ(early.status("com.example.forge.pro"), LicenseStatus::Licensed);
	const std::optional<LicenseEntitlement> entitlement = early.entitlement("com.example.forge.pro");
	ASSERT_TRUE(entitlement.has_value());
	EXPECT_EQ(entitlement->activationId, "2000000123456789");
	EXPECT_EQ(early.status("com.example.forge.monthly"), LicenseStatus::Trial);
	const std::optional<StoreKitEntitlementRecord> trusted = early.trustedRecord("com.example.forge.monthly");
	ASSERT_TRUE(trusted.has_value());
	EXPECT_EQ(trusted->kind, LicenseKind::Subscription);
	EXPECT_EQ(trusted->expiresAt, at("2026-12-31T00:00:00Z"));

	// The signed expiry wins over the record's, and the grace period ends 28 days after it.
	StoreKitLicensingProvider inGrace(file, StoreKitLauncher{}, at("2027-01-20T00:00:00Z"), signedThrough(fixtures::kTestRoot));
	EXPECT_EQ(inGrace.status("com.example.forge.monthly"), LicenseStatus::OfflineGrace);
	StoreKitLicensingProvider lapsed(file, StoreKitLauncher{}, at("2027-02-01T00:00:00Z"), signedThrough(fixtures::kTestRoot));
	EXPECT_EQ(lapsed.status("com.example.forge.monthly"), LicenseStatus::Expired);

	ASSERT_TRUE(StoreKitEntitlementStore(file).save({{"com.example.forge.pro", claiming("com.example.forge.pro", fixtures::kRevoked)}}).ok());
	EXPECT_EQ(early.status("com.example.forge.pro"), LicenseStatus::Revoked);
#else
	GTEST_SKIP() << "App Store signatures are checked only on the Mac";
#endif
}

TEST(StoreKitLicensing, ARecordThatFailsTheCheckDoesNotCount)
{
#if defined(__APPLE__)
	namespace fixtures = ofxgrip::testing::storekit;
	const std::filesystem::path file = recordsFile();
	StoreKitEntitlementRecord unsignedRecord = claiming("com.example.forge.pro", "");
	ASSERT_TRUE(StoreKitEntitlementStore(file).save({{"com.example.forge.pro", unsignedRecord}, {"com.example.forge.monthly", claiming("com.example.forge.monthly", fixtures::kPerpetual)}, {"com.example.forge.marker", claiming("com.example.forge.pro", fixtures::kWithoutMarker)}}).ok());
	StoreKitLicensingProvider provider(file, StoreKitLauncher{}, at("2026-12-23T00:00:00Z"), signedThrough(fixtures::kTestRoot));
	Error problem;
	EXPECT_FALSE(provider.trustedRecord("com.example.forge.pro", &problem).has_value());
	EXPECT_NE(problem.describe().find("no signed transaction"), std::string::npos) << problem.describe();
	EXPECT_EQ(provider.status("com.example.forge.pro"), LicenseStatus::Unlicensed);
	EXPECT_FALSE(provider.entitlement("com.example.forge.pro").has_value());
	// A real transaction copied under another product.
	EXPECT_FALSE(provider.trustedRecord("com.example.forge.monthly", &problem).has_value());
	EXPECT_NE(problem.describe().find("another product"), std::string::npos) << problem.describe();

	ASSERT_TRUE(StoreKitEntitlementStore(file).save({{"com.example.forge.pro", claiming("com.example.forge.pro", fixtures::kPerpetual)}}).ok());
	StoreKitTrust otherApp = signedThrough(fixtures::kTestRoot);
	otherApp.bundleId = "com.example.other";
	EXPECT_EQ(StoreKitLicensingProvider(file, StoreKitLauncher{}, at("2026-12-23T00:00:00Z"), otherApp).status("com.example.forge.pro"), LicenseStatus::Unlicensed);
	EXPECT_EQ(StoreKitLicensingProvider(file, StoreKitLauncher{}, at("2026-12-23T00:00:00Z"), signedThrough(fixtures::kOtherRoot)).status("com.example.forge.pro"), LicenseStatus::Unlicensed);
	StoreKitTrust apple;
	apple.bundleId = fixtures::kBundleId;
	EXPECT_EQ(StoreKitLicensingProvider(file, StoreKitLauncher{}, at("2026-12-23T00:00:00Z"), apple).status("com.example.forge.pro"), LicenseStatus::Unlicensed);
#else
	GTEST_SKIP() << "App Store signatures are checked only on the Mac";
#endif
}

TEST(StoreKitLicensing, AnUnreadableDateRefusesTheRecord)
{
	for (const char* key : {"purchaseDate", "expiresAt", "revokedAt", "verifiedAt"}) {
		PlistValue plist(PlistDict{{"productID", PlistValue("com.example.forge.yearly")}});
		StoreKitEntitlementRecord record;
		EXPECT_TRUE(StoreKitEntitlementRecord::fromPlist(plist, record));
		plist.set(key, PlistValue(PlistDate{"soon"}));
		EXPECT_FALSE(StoreKitEntitlementRecord::fromPlist(plist, record)) << key;
		plist.set(key, PlistValue("2027-01-01T00:00:00Z"));
		EXPECT_FALSE(StoreKitEntitlementRecord::fromPlist(plist, record)) << key;
	}
}

#if !defined(_WIN32)
TEST(StoreKitLicensing, ASaveThatDoesNotFitTheDiskKeepsTheRecords)
{
	StoreKitEntitlementStore store(recordsFile());
	StoreKitEntitlementRecord record;
	record.productId = "one";
	ASSERT_TRUE(store.save({{"one", record}}).ok());
	record.jws = std::string(2000, 'x');
	{
		const ofxgrip::testing::FullDisk full;
		EXPECT_FALSE(store.save({{"one", record}}).ok());
	}
	EXPECT_TRUE(store.record("one").has_value());
}
#endif
