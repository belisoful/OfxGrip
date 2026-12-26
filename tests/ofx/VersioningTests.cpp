// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The versioning feature on a native effect and on a manifest-based one, through the mini host.
#include <ofxgrip/core/VersioningExtension.hpp>
#include <ofxgrip/minihost/MiniHost.hpp>
#include <ofxgrip/ofx/Effect.hpp>
#include <ofxgrip/ofx/effect/InstanceStateCodec.hpp>
#include <ofxgrip/ofx/effect/Registration.hpp>
#include <ofxgrip/ofx/features/Versioning.hpp>

#include "ofxParam.h"

#include <gtest/gtest.h>

#include <map>

using namespace ofxgrip;
using namespace ofxgrip::minihost;

namespace {

constexpr StoredVersion kCurrent{3, {2, 1, 0}};

struct Seen {
	std::vector<std::string> migrations;
	Error answer;
	Versioning* versioning{nullptr};
	std::map<std::string, Bytes> state;
	std::vector<Time> keys;
};

Seen*& seen()
{
	static Seen* current = nullptr;
	return current;
}

class Renamed final : public ImageEffect {
public:
	void describe(EffectDescriptor& effect) override { effect.label = "Renamed"; }
	void describeInContext(ContextDescriptor& context) override
	{
		context.params().addDouble("old").defaultValue(0).range(0, 10);
		context.params().addDouble("middle").defaultValue(0).range(0, 10);
		latest_ = context.params().addDouble("new").defaultValue(0).range(0, 10);
		context.params().addInteger("whole").defaultValue(0).range(0, 10);
		context.params().addString("text");
		context.params().addDouble2D("center").doubleType(DoubleType::XYAbsolute).defaultCoordinates(CoordinateSystem::Normalised).defaultValue({0.5, 0.5});
		// The steps are out of order, and one names a parameter the effect does not have.
		std::vector<SchemaRenames> steps{{2, {{"middle", "new"}, {"old", "whole"}}}, {1, {{"old", "middle"}, {"ghost", "new"}}}, {0, {{"old", "text"}}}};
		seen()->versioning = &context.add<Versioning>(kCurrent, std::move(steps), [](unsigned from, unsigned to, Version version) {
			seen()->migrations.push_back(std::to_string(from) + "->" + std::to_string(to) + "@" + version.toString());
			return seen()->answer;
		});
	}
	Error created() override
	{
		PersistenceService& state = host().state();
		seen()->state.clear();
		for (const std::string& key : state.keys()) {
			state.load(key, seen()->state[key]);
		}
		return params().keyTimes(latest_, seen()->keys);
	}
	Error render(RenderFrame&) override { return Error::none(); }

private:
	DoubleParam latest_;
};

class VersioningFeature : public ::testing::Test {
protected:
	void SetUp() override
	{
		seen() = &seen_;
		start(HostOptions::spec());
	}
	void start(HostOptions options)
	{
		stop();
		EffectRegistration registration;
		registration.identifier = "com.belisoful.ofxgrip.test.versioning";
		const int index = registerEffect<Renamed>(std::move(registration));
		ASSERT_GE(index, 0);
		host_ = std::make_unique<MiniHost>(std::move(options));
		ASSERT_EQ(host_->load(PluginRegistry::instance().plugin(index), "/tmp/versioning.ofx.bundle"), kOfxStatOK);
		ASSERT_EQ(host_->describe(), kOfxStatOK);
	}
	void TearDown() override
	{
		stop();
		seen() = nullptr;
	}
	void stop()
	{
		instance_.reset();
		if (host_) {
			host_->unload();
		}
		host_.reset();
		PluginRegistry::instance().clear();
	}
	/*! Opens an instance as a project that holds `blobs` does. */
	void open(const std::map<std::string, Bytes>& blobs)
	{
		instance_ = host_->createInstance(kOfxImageEffectContextFilter, Project{}, {}, [&blobs](minihost::ParamSet& set) {
			set.find(kInstanceStateParameterKey)->setStringValue(encodeInstanceState(blobs));
			set.find("old")->setNumericValue({4});
		});
		ASSERT_NE(instance_, nullptr);
	}
	void openSavedBy(const StoredVersion& version) { open({{std::string(Versioning::kPersistenceKey), Versioning::encode(version)}}); }
	double value(const char* name) const { return numericValue(*instance_, name).at(0); }
	StoredVersion record() const
	{
		StoredVersion version;
		const auto found = seen_.state.find(std::string(Versioning::kPersistenceKey));
		EXPECT_NE(found, seen_.state.end());
		EXPECT_TRUE(found != seen_.state.end() && Versioning::decode(found->second, version).ok());
		return version;
	}

	Seen seen_;
	std::unique_ptr<MiniHost> host_;
	std::unique_ptr<Instance> instance_;
};

}  // namespace

TEST(VersionRecord, AnUnreadableOrNewerRecordIsRefused)
{
	const Bytes bytes = Versioning::encode(kCurrent);
	StoredVersion version;
	ASSERT_TRUE(Versioning::decode(bytes, version).ok());
	EXPECT_EQ(version, kCurrent);
	for (std::size_t cut = 0; cut < bytes.size(); ++cut) {
		EXPECT_FALSE(Versioning::decode(Bytes(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(cut)), version).ok());
	}
	Bytes newer = bytes;
	newer[4] = 9;
	EXPECT_EQ(Versioning::decode(newer, version).code(), ErrorCode::Codec);
}

TEST_F(VersioningFeature, ANewInstanceRecordsTheCurrentVersion)
{
	instance_ = host_->createInstance(kOfxImageEffectContextFilter, Project{});
	ASSERT_NE(instance_, nullptr);
	EXPECT_FALSE(seen_.versioning->stored().has_value());
	EXPECT_FALSE(seen_.versioning->migrated());
	EXPECT_TRUE(seen_.migrations.empty());
	EXPECT_EQ(record(), kCurrent);
}

TEST_F(VersioningFeature, WhatTheFrameworkStoresFirstDoesNotMakeANewInstanceOld)
{
	// The framework stores the project size (Q-RESOLVE-041) and the placed defaults
	// (Q-RESOLVE-005) before the feature runs.
	start(HostOptions::resolve21());
	instance_ = host_->createInstance(kOfxImageEffectContextFilter, Project{});
	ASSERT_NE(instance_, nullptr);
	EXPECT_GT(seen_.state.size(), 1u);
	EXPECT_FALSE(seen_.versioning->stored().has_value());
	EXPECT_TRUE(seen_.migrations.empty());
	EXPECT_EQ(record(), kCurrent);
}

TEST_F(VersioningFeature, AnOlderInstanceIsMigratedInOrderBeforeTheEffectIsCreated)
{
	openSavedBy({1, {1, 0, 0}});
	EXPECT_EQ(seen_.versioning->stored(), (StoredVersion{1, {1, 0, 0}}));
	EXPECT_TRUE(seen_.versioning->migrated());
	EXPECT_TRUE(seen_.versioning->migrationError().ok());
	EXPECT_EQ(seen_.migrations, std::vector<std::string>{"1->3@1.0.0"});
	EXPECT_EQ(value("middle"), 4);
	EXPECT_EQ(value("new"), 4);
	EXPECT_EQ(value("whole"), 4);
	EXPECT_EQ(record(), kCurrent);
}

TEST_F(VersioningFeature, ARenameKeepsTheKeyframes)
{
	instance_ = host_->createInstance(kOfxImageEffectContextFilter, Project{}, {}, [](minihost::ParamSet& set) {
		set.find(kInstanceStateParameterKey)->setStringValue(encodeInstanceState({{std::string(Versioning::kPersistenceKey), Versioning::encode({2, {}})}}));
		set.find("middle")->setNumericValueAt(1, {2});
		set.find("middle")->setNumericValueAt(5, {6});
	});
	ASSERT_NE(instance_, nullptr);
	EXPECT_TRUE(seen_.versioning->migrated());
	EXPECT_EQ(seen_.keys, (std::vector<Time>{1, 5}));
}

TEST_F(VersioningFeature, AFailedMigrationKeepsTheOldRecord)
{
	seen_.answer = Error::make(ErrorCode::Failed, "nope");
	openSavedBy({2, {2, 0, 0}});
	EXPECT_FALSE(seen_.versioning->migrated());
	EXPECT_EQ(seen_.versioning->migrationError().code(), ErrorCode::Failed);
	EXPECT_EQ(record(), (StoredVersion{2, {2, 0, 0}}));

	// A rename from a number to text fails before the hook runs.
	seen_.migrations.clear();
	openSavedBy({0, {}});
	EXPECT_EQ(seen_.versioning->migrationError().code(), ErrorCode::Value);
	EXPECT_TRUE(seen_.migrations.empty());
	EXPECT_EQ(record(), StoredVersion{});
}

TEST_F(VersioningFeature, TheSameAndANewerRecordStay)
{
	openSavedBy(kCurrent);
	EXPECT_FALSE(seen_.versioning->migrated());
	EXPECT_EQ(record(), kCurrent);
	openSavedBy({9, {9, 0, 0}});
	EXPECT_FALSE(seen_.versioning->migrated());
	EXPECT_EQ(record(), (StoredVersion{9, {9, 0, 0}}));
	EXPECT_TRUE(seen_.migrations.empty());
	EXPECT_EQ(value("new"), 0);
}

TEST_F(VersioningFeature, AnOlderPluginOfTheSameSchemaRunsTheHookOnly)
{
	openSavedBy({3, {2, 0, 5}});
	EXPECT_TRUE(seen_.versioning->migrated());
	EXPECT_EQ(seen_.migrations, std::vector<std::string>{"3->3@2.0.5"});
	EXPECT_EQ(value("new"), 0);
	EXPECT_EQ(record(), kCurrent);
}

TEST_F(VersioningFeature, StateWithoutAReadableRecordCountsAsSchemaZero)
{
	seen_.answer = Error::make(ErrorCode::Failed, "nope");
	open({{"something", Bytes{1}}});
	EXPECT_EQ(seen_.versioning->stored(), StoredVersion{});
	open({{std::string(Versioning::kPersistenceKey), Bytes{1, 2}}});
	EXPECT_EQ(seen_.versioning->stored(), StoredVersion{});
}

// ---- on a manifest-based effect ---------------------------------------------------------------

namespace {

std::vector<std::string>& order()
{
	static std::vector<std::string> calls;
	return calls;
}

/*! Notes the creation at one priority, and vetoes it when told to. */
class Observer final : public Extension {
public:
	Observer(std::string name, int priority, bool vetoes) : name_(std::move(name)), priority_(priority), vetoes_(vetoes) {}
	std::string name() const override { return name_; }
	std::vector<EventId> interests() const override { return {EventId::CreateInstance}; }
	int priority(EventId) const override { return priority_; }
	void handle(Event& event) override
	{
		order().push_back(name_);
		if (vetoes_) {
			event.error = Error::make(ErrorCode::Failed, "vetoed");
		}
	}

private:
	std::string name_;
	int priority_;
	bool vetoes_;
};

class Observed final : public Effect {
public:
	static inline bool vetoes{false};
	void loadExtensions(ExtensionSystem& system) override
	{
		system.load(std::make_unique<Observer>("late", kPriorityLast, false));
		system.load(std::make_unique<Observer>("beside", Versioning::kPriority, false));
		system.load(std::make_unique<Observer>("early", kPriorityFirst, vetoes));
	}
	Error onMigrate(unsigned, unsigned, Version) override
	{
		order().push_back("migrate");
		return Error::none();
	}
	Error render(RenderContext&) override { return Error::none(); }
};

std::vector<std::string> creationOrder(bool vetoes)
{
	Observed::vetoes = vetoes;
	order().clear();
	PluginRegistry::instance().clear();
	EffectManifest manifest;
	manifest.identity.ofxId = "com.belisoful.ofxgrip.test.versioning.manifest";
	manifest.identity.name = "Observed";
	manifest.version = Version{1, 0, 0};
	manifest.schemaVersion = 2;
	manifest.parameters.push_back(ParameterSpec::floatParam(1, "amount", "Amount", 0, 0, 1));
	const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<Observed>>(manifest));
	MiniHost host(HostOptions::spec());
	EXPECT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/observed.ofx.bundle"), kOfxStatOK);
	EXPECT_EQ(host.describe(), kOfxStatOK);
	std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, Project{}, {}, [](minihost::ParamSet& set) {
		set.find(kInstanceStateParameterKey)->setStringValue(encodeInstanceState({{std::string(Versioning::kPersistenceKey), Versioning::encode({1, {}})}}));
	});
	EXPECT_NE(instance, nullptr);
	if (instance) {
		auto* effect = static_cast<Effect*>(instance->props().getPointer(kOfxPropInstanceData));
		EXPECT_EQ(effect->versioningExtension(), effect->versioning());
		EXPECT_TRUE(effect->versioning()->migrated());
	}
	instance.reset();
	host.unload();
	PluginRegistry::instance().clear();
	return order();
}

}  // namespace

TEST(ManifestVersioning, RunsBetweenTheObserversOfTheCreation)
{
	EXPECT_EQ(creationOrder(false), (std::vector<std::string>{"early", "migrate", "beside", "late"}));
}

TEST(ManifestVersioning, AVetoStopsTheLaterObserversAndNotTheFeature)
{
	EXPECT_EQ(creationOrder(true), (std::vector<std::string>{"early", "migrate"}));
}
