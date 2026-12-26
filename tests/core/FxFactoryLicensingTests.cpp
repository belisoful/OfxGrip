// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/FxFactoryLicensing.hpp>
#include <ofxgrip/core/LicensingProviders.hpp>
#include <ofxgrip/core/StoreProviders.hpp>

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

using namespace ofxgrip;

namespace {

constexpr const char* kProduct = "6F1A2B3C-4D5E-4F60-8A7B-9C0D1E2F3A4B";

/*! An FxFactory that answers from fields and records what the provider asked. */
class FakeFxFactoryRuntime final : public FxFactoryRuntime {
public:
	bool installed() const override { return isInstalled; }
	FxFactoryVersion version() const override { return frameworkVersion; }
	unsigned licensingStatus(std::string_view) override { return rawStatus; }
	std::optional<unsigned> licensingStatus(std::string_view, FxFactoryVersion asked) override
	{
		askedVersion = asked;
		return versionedStatus;
	}
	bool licenseIsUpgradable(std::string_view) override { return upgradable; }
	void productInfo(std::string_view, std::function<void(const std::optional<FxFactoryProductInfo>&, const std::string&)> handler) override { handler(info, infoError); }
	bool observeStatus(std::string_view product, std::function<void(unsigned)> handler) override
	{
		observed = std::string(product);
		observer = std::move(handler);
		return true;
	}
	void stopObservingStatus(std::string_view) override
	{
		observed.clear();
		observer = nullptr;
	}
	void showProductUpdates(std::string_view, std::string_view version, bool force, std::function<void(const FxFactoryUpdateResponse&)> handler) override
	{
		updateVersion = std::string(version);
		updateForced = force;
		handler(updates);
	}
	bool updateCheckingEnabled(std::string_view) override { return checking; }
	void setUpdateCheckingEnabled(std::string_view, bool enabled) override { checking = enabled; }
	bool performLicensingAction(unsigned actions, std::string_view) override
	{
		lastActions = actions;
		return true;
	}
	bool contactFormAvailable() const override { return hasContactForm; }
	bool showContactForm(std::string_view recipient, std::string_view subject, std::string_view message) override
	{
		contact = std::string(recipient) + "|" + std::string(subject) + "|" + std::string(message);
		return true;
	}

	bool isInstalled{true};
	FxFactoryVersion frameworkVersion{9, 0, 7};
	unsigned rawStatus{kFxFactoryStatusUnlicensed};
	std::optional<unsigned> versionedStatus;
	FxFactoryVersion askedVersion;
	bool upgradable{false};
	std::optional<FxFactoryProductInfo> info;
	std::string infoError;
	std::string observed;
	std::function<void(unsigned)> observer;
	FxFactoryUpdateResponse updates;
	std::string updateVersion;
	bool updateForced{false};
	bool checking{true};
	unsigned lastActions{0};
	bool hasContactForm{true};
	std::string contact;
};

PlistValue policy(PlistArray packages, PlistArray processes)
{
	PlistValue allowProcesses;
	allowProcesses.set(std::string(kFxFactoryPackageId), PlistValue(std::move(processes)));
	PlistValue securityPolicy;
	securityPolicy.set("AllowPackages", PlistValue(std::move(packages)));
	securityPolicy.set("AllowProcesses", allowProcesses);
	PlistValue info;
	info.set("CFBundleIdentifier", "com.example.plugin");
	info.set("NSUpdateSecurityPolicy", securityPolicy);
	return info;
}

}  // namespace

TEST(FxFactoryLicensing, MapsFxFactoryStatusesAndReadsUnknownForTheRest)
{
	EXPECT_EQ(FxFactoryLicensingProvider::statusFromFxFactory(0), LicenseStatus::Unknown);
	EXPECT_EQ(FxFactoryLicensingProvider::statusFromFxFactory(kFxFactoryStatusInvalidUuid), LicenseStatus::InvalidProduct);
	EXPECT_EQ(FxFactoryLicensingProvider::statusFromFxFactory(kFxFactoryStatusUnlicensed), LicenseStatus::Unlicensed);
	EXPECT_EQ(FxFactoryLicensingProvider::statusFromFxFactory(kFxFactoryStatusLicensed), LicenseStatus::Licensed);
	// FxFactory's APIUnavailable, which only Swift callers see.
	EXPECT_EQ(FxFactoryLicensingProvider::statusFromFxFactory(4), LicenseStatus::Unknown);
}

TEST(FxFactoryLicensing, AnswersStatusEntitlementAndVersionGateThroughTheRuntime)
{
	auto runtime = std::make_shared<FakeFxFactoryRuntime>();
	FxFactoryLicensingProvider provider(runtime);
	EXPECT_EQ(provider.name(), "fxfactory");
	EXPECT_TRUE(provider.available());
	EXPECT_EQ(provider.status(kProduct), LicenseStatus::Unlicensed);
	EXPECT_FALSE(provider.entitlement(kProduct).has_value());

	runtime->rawStatus = kFxFactoryStatusLicensed;
	const std::optional<LicenseEntitlement> entitlement = provider.entitlement(kProduct);
	ASSERT_TRUE(entitlement.has_value());
	EXPECT_EQ(entitlement->productId, kProduct);
	EXPECT_EQ(entitlement->providerName, "fxfactory");
	EXPECT_EQ(entitlement->status, LicenseStatus::Licensed);

	// Before FxFactory 9.0.6 a license covers every version.
	EXPECT_EQ(provider.statusForVersion(kProduct, 3), LicenseStatus::Licensed);
	runtime->versionedStatus = kFxFactoryStatusUnlicensed;
	runtime->upgradable = true;
	EXPECT_EQ(provider.statusForVersion(kProduct, 3), LicenseStatus::Unlicensed);
	EXPECT_EQ(runtime->askedVersion, (FxFactoryVersion{3, 0, 0}));
	EXPECT_TRUE(provider.upgradeAvailable(kProduct));
	EXPECT_EQ(provider.fxFactoryVersion().toString(), "9.0.7");
}

TEST(FxFactoryLicensing, DeclaresItsCapabilitiesAndCombinesBuyWithShow)
{
	auto runtime = std::make_shared<FakeFxFactoryRuntime>();
	FxFactoryLicensingProvider provider(runtime);
	for (LicensingCapability capability : {LicensingCapability::Entitlement, LicensingCapability::VersionGating, LicensingCapability::ProductInfo, LicensingCapability::Buy, LicensingCapability::ShowProduct, LicensingCapability::UpdateChecking, LicensingCapability::Support}) {
		EXPECT_TRUE(provider.has(capability)) << static_cast<unsigned>(capability);
	}
	EXPECT_FALSE(provider.has(LicensingCapability::LicenseEntry));
	EXPECT_FALSE(provider.has(LicensingCapability::Activation));

	EXPECT_TRUE(provider.buy(kProduct));
	EXPECT_EQ(runtime->lastActions, kFxFactoryActionShow | kFxFactoryActionBuy);
	EXPECT_TRUE(provider.showProduct(kProduct));
	EXPECT_EQ(runtime->lastActions, kFxFactoryActionShow);

	runtime->hasContactForm = false;
	EXPECT_FALSE(provider.has(LicensingCapability::Support));
	EXPECT_FALSE(provider.showSupportForm("Subject", "Message"));
}

TEST(FxFactoryLicensing, ReportsStatusChangesAndStopsOnRequest)
{
	auto runtime = std::make_shared<FakeFxFactoryRuntime>();
	FxFactoryLicensingProvider provider(runtime);
	std::vector<LicenseStatus> seen;
	provider.startObserving(kProduct, [&seen](LicenseStatus status) { seen.push_back(status); });
	ASSERT_EQ(runtime->observed, kProduct);
	runtime->observer(kFxFactoryStatusLicensed);
	runtime->observer(kFxFactoryStatusUnlicensed);
	EXPECT_EQ(seen, (std::vector<LicenseStatus>{LicenseStatus::Licensed, LicenseStatus::Unlicensed}));
	provider.stopObserving(kProduct);
	EXPECT_TRUE(runtime->observed.empty());
}

TEST(FxFactoryLicensing, TranslatesProductInfoAndUpdateResponses)
{
	auto runtime = std::make_shared<FakeFxFactoryRuntime>();
	FxFactoryLicensingProvider provider(runtime);
	FxFactoryProductInfo info;
	info.name = "Metal Forge";
	info.latestVersion = "2.1.0";
	info.latestVersionRequiredOsVersion = "13.5";
	info.latestVersionRequiredFxFactoryVersion = "9.0.6";
	info.discontinued = true;
	info.priceUsd = 49.0;
	runtime->info = info;
	std::optional<LicenseProductInfo> fetched;
	provider.fetchProductInfo(kProduct, [&fetched](const std::optional<LicenseProductInfo>& product, const Error& error) {
		EXPECT_TRUE(error.ok());
		fetched = product;
	});
	ASSERT_TRUE(fetched.has_value());
	EXPECT_EQ(fetched->productName, "Metal Forge");
	EXPECT_EQ(fetched->latestVersion, "2.1.0");
	EXPECT_EQ(fetched->requiredOsVersion, "13.5");
	EXPECT_EQ(fetched->requiredStoreVersion, "9.0.6");
	EXPECT_TRUE(fetched->discontinued);
	EXPECT_DOUBLE_EQ(fetched->priceUsd, 49.0);

	runtime->info.reset();
	runtime->infoError = "offline";
	bool failed = false;
	provider.fetchProductInfo(kProduct, [&failed](const std::optional<LicenseProductInfo>& product, const Error& error) {
		failed = !product.has_value() && !error.ok() && error.describe().find("offline") != std::string::npos;
	});
	EXPECT_TRUE(failed);

	runtime->updates.newVersionFound = true;
	runtime->updates.postponed = true;
	runtime->updates.product = info;
	std::optional<LicenseUpdateInfo> update;
	provider.checkForUpdates(kProduct, "2.0.0", true, [&update](const LicenseUpdateInfo& answer) { update = answer; });
	ASSERT_TRUE(update.has_value());
	EXPECT_EQ(runtime->updateVersion, "2.0.0");
	EXPECT_TRUE(runtime->updateForced);
	EXPECT_TRUE(update->newVersionFound);
	EXPECT_TRUE(update->postponed);
	EXPECT_TRUE(update->error.ok());
	ASSERT_TRUE(update->product.has_value());
	EXPECT_EQ(update->product->latestVersion, "2.1.0");

	runtime->updates.error = "The server did not answer";
	provider.checkForUpdates(kProduct, "2.0.0", false, [&update](const LicenseUpdateInfo& answer) { update = answer; });
	EXPECT_FALSE(update->error.ok());

	EXPECT_TRUE(provider.updateCheckingEnabled(kProduct));
	provider.setUpdateCheckingEnabled(kProduct, false);
	EXPECT_FALSE(runtime->checking);
}

TEST(FxFactoryLicensing, TheContactFormSendsOnlyToFxFactory)
{
	auto runtime = std::make_shared<FakeFxFactoryRuntime>();
	FxFactoryLicensingProvider provider(runtime);
	EXPECT_TRUE(provider.showSupportForm("Subject", "Message"));
	EXPECT_EQ(runtime->contact, "|Subject|Message");
	EXPECT_TRUE(provider.showContactForm("developers@fxfactory.com", "S", "M"));
	EXPECT_EQ(runtime->contact, "developers@fxfactory.com|S|M");
	runtime->contact.clear();
	EXPECT_FALSE(provider.showContactForm("someone@example.com", "S", "M"));
	EXPECT_TRUE(runtime->contact.empty());
}

TEST(FxFactoryLicensing, WithoutFxFactoryItIsUnavailableAndAnswersUnknown)
{
	auto runtime = std::make_shared<FakeFxFactoryRuntime>();
	runtime->isInstalled = false;
	runtime->rawStatus = 0;
	FxFactoryLicensingProvider provider(runtime);
	EXPECT_FALSE(provider.available());
	EXPECT_EQ(provider.status(kProduct), LicenseStatus::Unknown);

	FxFactoryLicensingProvider none(nullptr);
	EXPECT_FALSE(none.available());
	EXPECT_EQ(none.status(kProduct), LicenseStatus::Unknown);
	EXPECT_FALSE(none.buy(kProduct));
}

TEST(FxFactoryLicensing, ChecksTheUpdateSecurityPolicy)
{
	const PlistArray processes{PlistValue(std::string(kFxFactoryBundleProcess)), PlistValue(std::string(kFxFactoryBundleProcessHelper))};
	EXPECT_TRUE(FxFactoryLicensingProvider::configurationProblems(policy({PlistValue(std::string(kFxFactoryPackageId))}, processes)).empty());

	const std::vector<std::string> missingHelper = FxFactoryLicensingProvider::configurationProblems(policy({PlistValue(std::string(kFxFactoryPackageId))}, {PlistValue(std::string(kFxFactoryBundleProcess))}));
	ASSERT_EQ(missingHelper.size(), 1u);
	EXPECT_NE(missingHelper[0].find(kFxFactoryBundleProcessHelper), std::string::npos);

	EXPECT_EQ(FxFactoryLicensingProvider::configurationProblems(policy({PlistValue("SOMEONEELSE")}, processes)).size(), 1u);

	PlistValue bare;
	bare.set("CFBundleIdentifier", "com.example.plugin");
	const std::vector<std::string> none = FxFactoryLicensingProvider::configurationProblems(bare);
	ASSERT_EQ(none.size(), 1u);
	EXPECT_NE(none[0].find("NSUpdateSecurityPolicy"), std::string::npos);
}

TEST(FxFactoryLicensing, ReadsTheBundleInfoPlist)
{
	const std::filesystem::path bundle = std::filesystem::temp_directory_path() / ("ofxgrip-fxfactory-" + ofxgrip::testing::currentTestTag()) / "Probe.ofx.bundle";
	std::filesystem::create_directories(bundle / "Contents");
	{
		std::ofstream out(bundle / "Contents" / "Info.plist", std::ios::binary | std::ios::trunc);
		const PlistArray processes{PlistValue(std::string(kFxFactoryBundleProcess)), PlistValue(std::string(kFxFactoryBundleProcessHelper))};
		out << writePlist(policy({PlistValue(std::string(kFxFactoryPackageId))}, processes));
	}
	FxFactoryLicensingProvider provider(std::make_shared<FakeFxFactoryRuntime>());
	EXPECT_TRUE(provider.hostConfigurationProblems(bundle).empty());
	EXPECT_EQ(provider.hostConfigurationProblems(bundle.parent_path() / "Missing.ofx.bundle").size(), 1u);
	std::error_code ec;
	std::filesystem::remove_all(bundle.parent_path(), ec);
}

TEST(FxFactoryLicensing, TheRegistryCreatesItUnderItsName)
{
	registerStoreLicensingProviders();
	const std::shared_ptr<LicensingProvider> provider = LicensingProviders::create("FxFactory");
	ASSERT_NE(provider, nullptr);
	EXPECT_EQ(provider->name(), "fxfactory");
	ASSERT_NE(dynamic_cast<FxFactoryLicensingProvider*>(provider.get()), nullptr);
}

TEST(FxFactoryLicensing, TheInstalledFrameworkAnswersForAnUnknownProduct)
{
	const std::shared_ptr<FxFactoryRuntime> runtime = systemFxFactoryRuntime();
	if (!runtime->installed()) {
		GTEST_SKIP() << "FxFactory is not installed";
	}
	// Read-only queries: FxFactory answers Unlicensed for an unused UUID and InvalidUUID for text
	// that is not a UUID.
	EXPECT_GE(runtime->version().major, 9u);
	EXPECT_EQ(runtime->licensingStatus("00000000-0000-0000-0000-000000000001"), kFxFactoryStatusUnlicensed);
	EXPECT_EQ(runtime->licensingStatus("not a uuid"), kFxFactoryStatusInvalidUuid);
	EXPECT_FALSE(runtime->licenseIsUpgradable("00000000-0000-0000-0000-000000000001"));
	EXPECT_TRUE(runtime->contactFormAvailable());
}
