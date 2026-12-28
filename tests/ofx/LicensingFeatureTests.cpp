// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The licensing of a native effect through the mini host: the parameters, the status, the snapshot,
// the menu, the watermark, the version gate, and the update window. `LicensingEffectTests.cpp` covers
// a manifest-based effect.
#include <ofxgrip/core/Licensing.hpp>
#include <ofxgrip/core/LicensingProviders.hpp>
#include <ofxgrip/ofx/features/Debug.hpp>
#include <ofxgrip/ofx/features/Licensing.hpp>

#include "FeatureRig.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

enum : ParameterId { kLicensed = 9996, kMenu = 9997 };

const char* const kToggle = Licensing::kStatusParamName;
const char* const kStoreMenu = Licensing::kMenuParamName;

/*! A licensed native effect with a debug menu. */
struct Licensed {
	std::shared_ptr<StaticLicensingProvider> provider{std::make_shared<StaticLicensingProvider>()};
	Licensing* feature{nullptr};
	std::unique_ptr<NativeRig> rig;

	explicit Licensed(LicensingSpec spec = {}, LicenseStatus initial = LicenseStatus::Licensed)
	{
		if (spec.provider.empty()) {
			spec.provider = "static";
		}
		provider->setStatus(initial);
		rig = std::make_unique<NativeRig>([this, spec](ContextDescriptor& context) {
			// The debug menu comes first, and its row still reaches the licensing.
			context.add<Debug>(std::set<std::string>{}, true);
			feature = &context.add<Licensing>(spec, LicensedProduct{"com.test.licensed", "Licensed Effect", Version{2, 1, 0}}, provider);
		});
	}
	bool toggle() const { return rig->value(kToggle) != 0; }
	/*! Picks a row of a menu by the text it contains. */
	void pick(const char* menu, std::string_view text)
	{
		const std::vector<std::string> rows = rig->instance->param(menu)->props().getStrings(kOfxParamPropChoiceOption);
		const auto found = std::find_if(rows.begin(), rows.end(), [&](const std::string& row) { return row.find(text) != std::string::npos; });
		ASSERT_NE(found, rows.end()) << text;
		ASSERT_EQ(rig->edit(menu, static_cast<double>(found - rows.begin())), kOfxStatOK);
		EXPECT_EQ(rig->value(menu), 0) << text;
	}
	RenderSnapshot snapshot() const
	{
		RenderSnapshotBuilder builder;
		feature->buildSnapshot(rig->effect(), builder);
		return builder.build();
	}
	std::string lastMessage() const { return rig->instance->messages().empty() ? std::string() : rig->instance->messages().back(); }
	/*! Whether a rendered frame carries a mark. The effect leaves the output as the host made it. */
	bool marks() const
	{
		minihost::RenderRequest request;
		const minihost::RenderResult result = rig->instance->render(request);
		EXPECT_TRUE(result.ok());
		const ImageView view = result.image.view();
		for (int y = view.desc.bounds.y1; y < view.desc.bounds.y2; ++y) {
			for (int x = view.desc.bounds.x1; x < view.desc.bounds.x2; ++x) {
				if (readComponent(view.pixel(x, y), view.desc.depth, 0) > 0.02f) {
					return true;
				}
			}
		}
		return false;
	}
};

}  // namespace

TEST(LicensingFeature, MapsAStatusToTheStateOfASnapshot)
{
	EXPECT_EQ(licenseStateFor(LicenseStatus::Licensed), LicenseState::Licensed);
	EXPECT_EQ(licenseStateFor(LicenseStatus::OfflineGrace), LicenseState::Licensed);
	EXPECT_EQ(licenseStateFor(LicenseStatus::Trial), LicenseState::Trial);
	EXPECT_EQ(licenseStateFor(LicenseStatus::Revoked), LicenseState::Unlicensed);
	EXPECT_EQ(licenseStateFor(LicenseStatus::Unknown), LicenseState::Unknown);
}

TEST(LicensingFeature, TheStoresRegisterWithTheBuiltInProviders)
{
	const std::vector<std::string> names = LicensingProviders::names();
	for (const char* name : {"static", "trial", "file", "fxfactory", "storekit"}) {
		EXPECT_NE(std::find(names.begin(), names.end(), name), names.end()) << name;
		EXPECT_NE(LicensingProviders::create(name), nullptr) << name;
	}
}

TEST(LicensingFeature, TheManifestRecordsListTheProvidersActions)
{
	const ParameterSpec toggle = licenseStatusParameter(kLicensed, "ofxgrip_licensed");
	EXPECT_EQ(toggle.type, ParameterType::Toggle);
	EXPECT_TRUE(toggle.hostFlags.has(HostFlag::Hidden));
	EXPECT_FALSE(toggle.hasState());
	StaticLicensingProvider provider;
	LicensingSpec spec;
	ParameterSpec menu = licensingMenuParameter(spec, &provider, kMenu, "ofxgrip_licensing");
	EXPECT_EQ(menu.type, ParameterType::Menu);
	ASSERT_EQ(menu.options.size(), 7u);  // title, buy, show, enter, deactivate, updates, refresh
	EXPECT_EQ(menu.options[1].key, kLicensingMenuKeyBuy);
	EXPECT_EQ(menu.options.back().key, kLicensingMenuKeyRefresh);
	spec.showBuyButton = false;
	spec.showProductButton = false;
	spec.autoChecking = false;
	menu = licensingMenuParameter(spec, &provider, kMenu, "ofxgrip_licensing");
	EXPECT_EQ(menu.options.size(), 4u);
	menu = licensingMenuParameter(spec, nullptr, kMenu, "ofxgrip_licensing");
	EXPECT_EQ(menu.options.size(), 2u);
	TrialLicensingProvider trial;
	menu = licensingMenuParameter(LicensingSpec{}, &trial, kMenu, "ofxgrip_licensing");
	EXPECT_EQ(menu.options.size(), 2u);
}

TEST(LicensingFeature, MirrorsTheProviderIntoTheToggleTheSnapshotAndTheFrame)
{
	Licensed test;
	EXPECT_TRUE(test.rig->secret(kToggle));
	EXPECT_EQ(test.feature->provider(), test.provider.get());
	EXPECT_EQ(test.feature->productId(), "com.test.licensed");
	EXPECT_EQ(test.feature->productVersion(), "2.1.0");
	EXPECT_EQ(test.feature->status(), LicenseStatus::Licensed);
	EXPECT_TRUE(test.toggle());
	EXPECT_EQ(test.feature->statusChanges(), 1);
	EXPECT_FALSE(test.marks());
	EXPECT_FALSE(test.feature->watermarkFor(LicenseStatus::Licensed).has_value());
	EXPECT_FALSE(test.feature->watermarkFor(LicenseStatus::OfflineGrace).has_value());
	EXPECT_FALSE(test.feature->watermarkFor(LicenseStatus::Trial).has_value()) << "watermarkTrial is off";
	ASSERT_TRUE(test.feature->watermarkFor(LicenseStatus::Unlicensed).has_value());
	EXPECT_EQ(test.feature->watermarkFor(LicenseStatus::Unlicensed)->text, "Licensed Effect");
	// The provider's report changes all three.
	test.provider->setStatus(LicenseStatus::Trial);
	EXPECT_EQ(test.feature->status(), LicenseStatus::Trial);
	EXPECT_TRUE(test.toggle());
	test.provider->setStatus(LicenseStatus::Revoked);
	EXPECT_FALSE(test.toggle());
	EXPECT_EQ(test.feature->statusChanges(), 3);
	EXPECT_EQ(test.snapshot().license(), LicenseState::Unlicensed);
	EXPECT_TRUE(test.marks());
	// An edit to the toggle is reverted.
	EXPECT_EQ(test.rig->edit(kToggle, 1), kOfxStatOK);
	EXPECT_FALSE(test.toggle());
}

TEST(LicensingFeature, TheMenuRunsTheProvidersActions)
{
	Licensed test;
	test.pick(kStoreMenu, "Buy");
	EXPECT_EQ(test.provider->buys, 1);
	test.pick(kStoreMenu, "Show Product");
	EXPECT_EQ(test.provider->shows, 1);
	test.pick(kStoreMenu, "Enter License");
	EXPECT_EQ(test.provider->entries, 1);
	test.pick(kStoreMenu, "Check for Updates");
	EXPECT_EQ(test.provider->updateChecks, 1);
	EXPECT_NE(test.lastMessage().find("99.0.0"), std::string::npos);
	test.pick(kStoreMenu, "Deactivate");
	EXPECT_EQ(test.provider->deactivations, 1);
	EXPECT_EQ(test.feature->status(), LicenseStatus::Unlicensed);
	EXPECT_FALSE(test.toggle());
	test.pick(kStoreMenu, "Refresh");
	EXPECT_NE(test.lastMessage().find("unlicensed"), std::string::npos);
	const std::size_t said = test.rig->instance->messages().size();
	EXPECT_EQ(test.rig->edit(kStoreMenu, 0), kOfxStatOK);
	test.feature->activate("nonesuch");
	EXPECT_EQ(test.rig->instance->messages().size(), said);
}

TEST(LicensingFeature, TheDebugMenuForcesAStatus)
{
	Licensed test({}, LicenseStatus::Revoked);
	test.pick(Debug::kParamName, "force Licensed");
	EXPECT_EQ(test.feature->status(), LicenseStatus::Licensed);
	EXPECT_TRUE(test.toggle());
	test.pick(Debug::kParamName, "force Trial");
	EXPECT_EQ(test.feature->status(), LicenseStatus::Trial);
	test.pick(Debug::kParamName, "force Unlicensed");
	EXPECT_EQ(test.feature->status(), LicenseStatus::Unlicensed);
	test.pick(Debug::kParamName, "clear override");
	EXPECT_EQ(test.feature->status(), LicenseStatus::Revoked);
	test.pick(Debug::kParamName, "Reveal");
	EXPECT_EQ(test.feature->status(), LicenseStatus::Revoked);
}

TEST(LicensingFeature, GatesByVersionAndUpdateWindow)
{
	LicensingSpec spec;
	spec.licensedVersion = "*";
	spec.releaseDate = "2026-10-15";
	spec.watermarkTrial = true;
	spec.trialWatermark = WatermarkConfiguration::trial("");
	spec.trialWatermark->opacity = 0.9;
	spec.unlicensedWatermark = WatermarkConfiguration::unlicensed("Custom");
	Licensed test(spec);
	// The holder is licensed for 1.x only: 2.x reads Unlicensed with an upgrade on offer.
	test.provider->licensedMajor = 1;
	test.feature->refresh();
	EXPECT_EQ(test.feature->status(), LicenseStatus::Unlicensed);
	EXPECT_TRUE(test.feature->upgradeAvailable());
	test.provider->licensedMajor = 2;
	test.feature->refresh();
	EXPECT_EQ(test.feature->status(), LicenseStatus::Licensed);
	// A perpetual license whose update window closed before this release reads Expired.
	LicenseEntitlement e;
	e.productId = test.feature->productId();
	e.providerName = "static";
	e.status = LicenseStatus::Licensed;
	ASSERT_TRUE(parseIso8601("2026-01-01", e.updatesUntil));
	test.provider->setEntitlement(e);
	test.feature->refresh();
	EXPECT_EQ(test.feature->status(), LicenseStatus::Expired);
	EXPECT_TRUE(test.feature->upgradeAvailable());
	const RenderSnapshot snapshot = test.snapshot();
	EXPECT_EQ(snapshot.license(), LicenseState::Unlicensed);
	ASSERT_NE(snapshot.extra(Licensing::kSnapshotKey), nullptr);
	LicenseEntitlement carried;
	ASSERT_TRUE(LicenseEntitlement::decode(*snapshot.extra(Licensing::kSnapshotKey), carried).ok());
	EXPECT_EQ(carried.productId, e.productId);
	// A window still open keeps the status, and a subscription has no window.
	ASSERT_TRUE(parseIso8601("2027-01-01", e.updatesUntil));
	test.provider->setEntitlement(e);
	test.feature->refresh();
	EXPECT_EQ(test.feature->status(), LicenseStatus::Licensed);
	e.kind = LicenseKind::Subscription;
	ASSERT_TRUE(parseIso8601("2026-01-01", e.updatesUntil));
	test.provider->setEntitlement(e);
	test.feature->refresh();
	EXPECT_EQ(test.feature->status(), LicenseStatus::Licensed);
	// The watermarks come from the spec, with the name filled in.
	ASSERT_TRUE(test.feature->watermarkFor(LicenseStatus::Trial).has_value());
	EXPECT_EQ(test.feature->watermarkFor(LicenseStatus::Trial)->text, "Licensed Effect Trial");
	EXPECT_EQ(test.feature->watermarkFor(LicenseStatus::Trial)->opacity, 0.9);
	EXPECT_EQ(test.feature->watermarkFor(LicenseStatus::Expired)->text, "Custom");
}

TEST(LicensingFeature, KeepsTheEntitlementInTheProjectForAnInstanceWithoutAProvider)
{
	LicenseEntitlement e;
	e.productId = "com.test.licensed";
	e.providerName = "static";
	std::map<std::string, Bytes> blobs;
	{
		Licensed test;
		test.provider->setEntitlement(e);
		test.provider->setStatus(LicenseStatus::Trial);
		ASSERT_EQ(test.rig->instance->syncPrivateData(), kOfxStatOK);
		blobs = test.rig->saved();
		ASSERT_EQ(blobs.count(std::string(Licensing::kPersistenceKey)), 1u);
	}
	Licensing* feature = nullptr;
	NativeRig rig([&feature](ContextDescriptor& context) {
		LicensingSpec spec;
		spec.provider = "nonesuch";
		spec.releaseDate = "someday";
		spec.watermarkUnlicensed = false;
		feature = &context.add<Licensing>(spec, LicensedProduct{"com.test.licensed", "", Version{1, 0, 0}});
	});
	rig.openWith(blobs);
	EXPECT_EQ(feature->provider(), nullptr);
	ASSERT_TRUE(feature->entitlement().has_value());
	EXPECT_EQ(feature->entitlement()->productId, e.productId);
	EXPECT_EQ(feature->status(), LicenseStatus::Unknown);
	EXPECT_FALSE(feature->buy());
	EXPECT_FALSE(feature->showProduct());
	EXPECT_FALSE(feature->showLicenseEntry());
	feature->deactivate();
	feature->checkForUpdates();
	EXPECT_FALSE(feature->watermarkFor(LicenseStatus::Unlicensed).has_value());
	EXPECT_FALSE(feature->watermarkFor(LicenseStatus::Trial).has_value());
	EXPECT_EQ(rig.instance->param(kStoreMenu)->props().getStrings(kOfxParamPropChoiceOption).size(), 2u);
}

TEST(LicensingFeature, TheInstancesOfADeclarationShareAProvider)
{
	std::vector<Licensing*> made;
	NativeRig rig([&made](ContextDescriptor& context) {
		LicensingSpec spec;
		spec.provider = "static";
		spec.settings["status"] = Value("unlicensed");
		made.push_back(&context.add<Licensing>(spec, LicensedProduct{"com.test.shared", "Shared", Version{1, 0, 0}}));
	});
	Licensing* first = made.back();
	std::unique_ptr<minihost::Instance> second = rig.make();
	ASSERT_NE(second, nullptr);
	Licensing* other = made.back();
	ASSERT_NE(first, other);
	ASSERT_EQ(first->provider(), other->provider());
	auto* provider = dynamic_cast<StaticLicensingProvider*>(first->provider());
	ASSERT_NE(provider, nullptr);
	provider->setStatus(LicenseStatus::Licensed);
	EXPECT_TRUE(first->isLicensed());
	EXPECT_TRUE(other->isLicensed());
	second.reset();
	provider->setStatus(LicenseStatus::Unlicensed);
	EXPECT_FALSE(first->isLicensed());
}

TEST(LicensingFeature, TakesReportsFromTheProvidersThreadUntilTheInstanceEnds)
{
	Licensed test({}, LicenseStatus::Unlicensed);
	std::thread([&] { test.provider->setStatus(LicenseStatus::Licensed); }).join();
	EXPECT_TRUE(test.feature->isLicensed());
	EXPECT_TRUE(test.toggle());
	std::thread reports([&] {
		for (int i = 0; i < 200; ++i) {
			test.provider->setStatus(i % 2 == 0 ? LicenseStatus::Unlicensed : LicenseStatus::Licensed);
		}
	});
	test.rig->instance.reset();
	reports.join();
}

TEST(LicensingFeature, AReportIsHeldToTheVersionToo)
{
	LicensingSpec spec;
	spec.licensedVersion = "2";
	Licensed test(spec, LicenseStatus::Unlicensed);
	test.provider->licensedMajor = 1;
	test.provider->setStatus(LicenseStatus::Licensed);
	EXPECT_EQ(test.feature->status(), LicenseStatus::Unlicensed) << "a license for 1.x";
	test.provider->licensedMajor = 2;
	test.provider->setStatus(LicenseStatus::Licensed);
	EXPECT_EQ(test.feature->status(), LicenseStatus::Licensed);
}

namespace {

/*! A store whose license ends with time, which it does not report. */
class Lapsing final : public LicensingProvider {
public:
	std::string name() const override { return "lapsing"; }
	bool available() const override { return true; }
	LicenseStatus status(std::string_view) override
	{
		++asked;
		return now;
	}
	void startObserving(std::string_view, LicenseStatusHandler) override {}
	void stopObserving(std::string_view) override {}
	bool reportsLapses() const noexcept override { return reports; }
	std::atomic<LicenseStatus> now{LicenseStatus::Trial};
	std::atomic<int> asked{0};
	bool reports{false};
};

}  // namespace

TEST(LicensingFeature, ARenderAsksAgainForAStatusThatEndsWithTime)
{
	const auto provider = std::make_shared<Lapsing>();
	Licensing* feature = nullptr;
	NativeRig rig([&](ContextDescriptor& context) {
		feature = &context.add<Licensing>(LicensingSpec{}, LicensedProduct{"com.test.lapsing", "Lapsing", Version{1, 0, 0}}, provider);
	});
	const auto rendered = [&] {
		RenderSnapshotBuilder builder;
		feature->buildSnapshot(rig.effect(), builder);
		return builder.build().license();
	};
	const int asked = provider->asked;
	provider->now = LicenseStatus::Expired;
	EXPECT_EQ(rendered(), LicenseState::Trial) << "the last answer still holds";
	EXPECT_EQ(provider->asked, asked);

	feature->recheck = std::chrono::steady_clock::duration::zero();
	EXPECT_EQ(rendered(), LicenseState::Unlicensed);
	EXPECT_EQ(feature->status(), LicenseStatus::Expired);
	EXPECT_EQ(provider->asked, asked + 1);
	EXPECT_EQ(rendered(), LicenseState::Unlicensed);
	EXPECT_EQ(provider->asked, asked + 1) << "an ended license does not end again";

	// A store that reports the end itself is not asked.
	provider->now = LicenseStatus::Trial;
	feature->refresh();
	provider->reports = true;
	provider->now = LicenseStatus::Expired;
	EXPECT_EQ(rendered(), LicenseState::Trial);
}
