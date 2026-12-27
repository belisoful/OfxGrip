// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ChannelRelay.hpp>

#include "FakeServices.hpp"

#include "../TestEnvironment.hpp"
#include "../WindowThreadPump.hpp"
#if defined(_WIN32)
#include "WinTestHost.hpp"
#endif

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

enum : ParameterId { kAmount = 1, kStatus = 2, kOther = 3 };

std::filesystem::path freshRoot()
{
	static int counter = 0;
	const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("ofxgrip-relay-" + ofxgrip::testing::currentTestTag() + "-" + std::to_string(++counter));
	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
	return dir;
}

EffectManifest manifest()
{
	EffectManifest m;
	m.identity.ofxId = "com.test.relay";
	m.identity.uuid = "22222222-3333-4444-8555-666666666666";
	m.identity.name = "Relay";
	m.version = Version{2, 0, 1};
	m.parameters.push_back(ParameterSpec::floatParam(kAmount, "amount", "Amount", 0.5, 0, 1));
	ParameterSpec status = ParameterSpec::stringParam(kStatus, "link", "Link", "");
	status.type = ParameterType::Status;
	m.parameters.push_back(status);
	m.parameters.push_back(ParameterSpec::floatParam(kOther, "other", "Other", 0.5, 0, 1));
	return m;
}

ChannelSettings quietSettings()
{
	ChannelSettings s;
	s.heartbeatInterval = 0;
	s.statusKey = "link";
	return s;
}

Preset amountPreset(double amount)
{
	Preset p;
	p.name = "From companion";
	p.values[kAmount] = Value(amount);
	return p;
}

struct Rig {
	Rig() : host(manifest()), mailbox(std::make_shared<ChannelMailbox>(freshRoot()))
	{
		host.fakes().ident.instanceId = "com.test.relay#1";
		host.fakes().hostProfile.hostName = "FakeHost";
		host.fakes().timeService.bounds = {10, 109};
		mailbox->clock = [this] { return now; };
	}
	FakeEffectHost host;
	std::shared_ptr<ChannelMailbox> mailbox;
	std::int64_t now{1'000'000};
};

}  // namespace

TEST(ChannelRelay, ReadsItsSettingsFromTheManifest)
{
	EffectManifest m = manifest();
	ChannelSettings defaults = ChannelSettings::fromManifest(m);
	EXPECT_TRUE(defaults.applyOnReceive);
	EXPECT_TRUE(defaults.keyframes);
	EXPECT_TRUE(defaults.undo);
	EXPECT_EQ(defaults.heartbeatInterval, 15.0);
	EXPECT_EQ(defaults.presenceWindow, 45.0);
	EXPECT_TRUE(defaults.statusKey.empty());
	EXPECT_FALSE(defaults.pickup);
	EXPECT_EQ(defaults.broadcastLifetime, 86400.0);
	m.properties["channelApplyOnReceive"] = Value(false);
	m.properties["channelKeyframes"] = Value(false);
	m.properties["channelUndo"] = Value(false);
	m.properties["channelHeartbeat"] = Value(5.0);
	m.properties["channelStatus"] = Value("link");
	m.properties["channelPickup"] = Value(true);
	m.properties["channelBroadcastLifetime"] = Value(60.0);
	ChannelSettings s = ChannelSettings::fromManifest(m);
	EXPECT_FALSE(s.applyOnReceive);
	EXPECT_FALSE(s.keyframes);
	EXPECT_FALSE(s.undo);
	EXPECT_EQ(s.heartbeatInterval, 5.0);
	EXPECT_EQ(s.presenceWindow, 15.0);
	EXPECT_EQ(s.statusKey, "link");
	EXPECT_TRUE(s.pickup);
	EXPECT_EQ(s.broadcastLifetime, 60.0);
	m.properties["channelHeartbeat"] = Value(-1.0);
	EXPECT_EQ(ChannelSettings::fromManifest(m).heartbeatInterval, 0.0);
	EXPECT_EQ(ChannelSettings::fromManifest(m).presenceWindow, 45.0);
}

TEST(ChannelRelay, RegistersTheInstanceAndReportsTheLink)
{
	Rig rig;
	ChannelRelayExtension relay(rig.mailbox, quietSettings());
	ASSERT_TRUE(relay.load(rig.host, 0));
	EXPECT_FALSE(relay.heartbeatRunning());

	const std::vector<ChannelInstanceRecord> records = rig.mailbox->instanceRecords();
	ASSERT_EQ(records.size(), 1u);
	EXPECT_EQ(records[0], relay.record());
	EXPECT_EQ(records[0].pluginUuid, "22222222-3333-4444-8555-666666666666");
	EXPECT_EQ(records[0].pluginId, "com.test.relay");
	EXPECT_EQ(records[0].pluginName, "Relay");
	EXPECT_EQ(records[0].pluginVersion, "2.0.1");
	EXPECT_EQ(records[0].instanceId, "com.test.relay#1");
	EXPECT_EQ(records[0].processId, currentProcessId());
	EXPECT_EQ(records[0].hostName, "FakeHost");
	EXPECT_EQ(records[0].timelineIn, 10.0);
	EXPECT_EQ(records[0].timelineOut, 109.0);
	EXPECT_EQ(records[0].frameRate, 24.0);

	EXPECT_EQ(relay.status(), ChannelLinkStatus::Idle);
	EXPECT_EQ(rig.host.params().valueRef(kStatus), Value(relay.statusText()));
	EXPECT_EQ(relay.statusText(), "Companion link: ready; no companion present");

	ASSERT_TRUE(rig.mailbox->writeCompanionPresence("com.test.companion", "1").ok());
	EXPECT_EQ(relay.refreshStatus(), ChannelLinkStatus::Connected);
	EXPECT_EQ(relay.statusText(), "Companion link: connected");
	rig.host.fakes().currentPhase = Phase::InstanceChanged;
	ASSERT_TRUE(rig.host.change("other").ok());
	EXPECT_EQ(rig.host.params().valueRef(kStatus), Value("Companion link: connected"));

	// The heartbeat refreshes the record; a trimmed effect rewrites it on the next callback.
	rig.now += 60'000;
	relay.heartbeat();
	EXPECT_EQ(relay.status(), ChannelLinkStatus::Idle);
	EXPECT_EQ(rig.mailbox->instanceRecords()[0].lastSeen, rig.now);
	rig.host.fakes().timeService.bounds = {20, 49};
	ASSERT_TRUE(rig.host.change("other").ok());
	EXPECT_EQ(rig.mailbox->instanceRecords()[0].timelineOut, 49.0);
	EXPECT_EQ(rig.host.params().valueRef(kStatus), Value("Companion link: ready; no companion present"));

	// Destroying the instance removes its record.
	ASSERT_TRUE(rig.host.post(EventId::DestroyInstance).ok());
	EXPECT_TRUE(rig.mailbox->instanceRecords().empty());
	EXPECT_EQ(relay.status(), ChannelLinkStatus::Unavailable);
	EXPECT_EQ(relay.statusText(), "Companion link: unavailable (the channel folder cannot be written)");
}

TEST(ChannelRelay, AppliesInboxPresetsOnWritableCallbacks)
{
	Rig rig;
	ChannelRelayExtension relay(rig.mailbox, quietSettings());
	ASSERT_TRUE(relay.load(rig.host, 0));
	const ChannelInstanceRecord self = relay.record();
	FakeParameterService& params = rig.host.params();

	ASSERT_TRUE(rig.mailbox->enqueue(amountPreset(0.9).toPlist(), self.pluginUuid, "", 0, "companion", "Everyone").ok());
	rig.now += 1;
	ASSERT_TRUE(rig.mailbox->enqueue(amountPreset(0.2).toPlist(), self.pluginUuid, self.instanceId, self.processId, "companion", "Mine").ok());
	ASSERT_TRUE(rig.mailbox->enqueue(amountPreset(0.4).toPlist(), self.pluginUuid, "another#9", self.processId, "companion", "Theirs").ok());
	relay.heartbeat();
	EXPECT_EQ(relay.pendingCount(), 2u);

	rig.host.fakes().currentPhase = Phase::InstanceChanged;
	ASSERT_TRUE(rig.host.change("other").ok());
	// Oldest first: the broadcast, then the addressed preset.
	EXPECT_EQ(params.valueRef(kAmount), Value(0.2));
	EXPECT_EQ(relay.pendingCount(), 0u);
	const std::vector<ChannelMessage> left = rig.mailbox->inbox(self.pluginUuid);
	ASSERT_EQ(left.size(), 2u);
	EXPECT_EQ(left[0].name, "Everyone");
	EXPECT_EQ(left[1].name, "Theirs");

	// The broadcast applies once per instance.
	params.valueRef(kAmount) = Value(0.6);
	ASSERT_TRUE(rig.host.change("other").ok());
	EXPECT_EQ(params.valueRef(kAmount), Value(0.6));
	relay.heartbeat();
	EXPECT_EQ(relay.pendingCount(), 0u);

	// A change of the status parameter itself does not run the inbox.
	ASSERT_TRUE(rig.mailbox->enqueue(amountPreset(0.3).toPlist(), self.pluginUuid, self.instanceId, self.processId, "companion", "Later").ok());
	ASSERT_TRUE(rig.host.change("link").ok());
	EXPECT_EQ(params.valueRef(kAmount), Value(0.6));

	// A filter holds a message back for a later pass.
	relay.filter = [](const ChannelMessage& m) { return m.name != "Later"; };
	EXPECT_EQ(relay.processInbox(), 0u);
	EXPECT_EQ(relay.pendingCount(), 1u);
	relay.filter = nullptr;
	EXPECT_EQ(relay.processInbox(), 1u);
	EXPECT_EQ(params.valueRef(kAmount), Value(0.3));

	// A preset for another plug-in fails the compatibility check, is logged, and is consumed.
	Preset foreign = amountPreset(0.8);
	foreign.pluginUuid = "99999999-0000-4000-8000-000000000000";
	ASSERT_TRUE(rig.mailbox->enqueue(foreign.toPlist(), self.pluginUuid, self.instanceId, self.processId, "companion", "Foreign").ok());
	EXPECT_EQ(relay.processInbox(), 0u);
	EXPECT_EQ(params.valueRef(kAmount), Value(0.3));
	EXPECT_EQ(rig.mailbox->inbox(self.pluginUuid, self.instanceId, self.processId).size(), 1u);
}

TEST(ChannelRelay, ANewInstanceLeavesEarlierBroadcastsAlone)
{
	Rig rig;
	const std::string uuid = manifest().identity.uuid;
	ASSERT_TRUE(rig.mailbox->enqueue(amountPreset(0.9).toPlist(), uuid, "", 0, "companion", "Before").ok());
	ASSERT_TRUE(rig.mailbox->enqueue(amountPreset(0.4).toPlist(), uuid, "com.test.relay#1", currentProcessId(), "companion", "Mine").ok());
	ChannelRelayExtension relay(rig.mailbox, quietSettings());
	ASSERT_TRUE(relay.load(rig.host, 0));
	EXPECT_EQ(relay.processInbox(), 1u);
	EXPECT_EQ(rig.host.params().valueRef(kAmount), Value(0.4));
	EXPECT_EQ(rig.mailbox->inbox(uuid).size(), 1u) << "the other instances still need it";
	ASSERT_TRUE(rig.mailbox->enqueue(amountPreset(0.7).toPlist(), uuid, "", 0, "companion", "After").ok());
	EXPECT_EQ(relay.processInbox(), 1u);
	EXPECT_EQ(rig.host.params().valueRef(kAmount), Value(0.7));
}

TEST(ChannelRelay, RemovesABroadcastAfterItsLifetime)
{
	for (const double lifetime : {60.0, 0.0}) {
		Rig rig;
		ChannelSettings settings = quietSettings();
		settings.broadcastLifetime = lifetime;
		ChannelRelayExtension relay(rig.mailbox, settings);
		ASSERT_TRUE(relay.load(rig.host, 0));
		const ChannelInstanceRecord self = relay.record();
		ASSERT_TRUE(rig.mailbox->enqueue(amountPreset(0.9).toPlist(), self.pluginUuid, "", 0, "companion", "Everyone").ok());
		ASSERT_TRUE(rig.mailbox->enqueue(amountPreset(0.4).toPlist(), self.pluginUuid, self.instanceId, self.processId, "companion", "Mine").ok());
		rig.now += 60'000;
		relay.heartbeat();
		EXPECT_EQ(rig.mailbox->inbox(self.pluginUuid).size(), 2u);
		rig.now += 1;
		relay.heartbeat();
		EXPECT_EQ(rig.mailbox->inbox(self.pluginUuid).size(), lifetime > 0 ? 1u : 2u);
	}
}

TEST(ChannelRelay, LeavesTheInboxAloneWhenApplyOnReceiveIsOff)
{
	Rig rig;
	ChannelSettings settings = quietSettings();
	settings.applyOnReceive = false;
	settings.undo = false;
	ChannelRelayExtension relay(rig.mailbox, settings);
	ASSERT_TRUE(relay.load(rig.host, 0));
	const ChannelInstanceRecord self = relay.record();
	ASSERT_TRUE(rig.mailbox->enqueue(amountPreset(0.9).toPlist(), self.pluginUuid, self.instanceId, self.processId, "companion", "Mine").ok());
	rig.host.fakes().currentPhase = Phase::InstanceChanged;
	ASSERT_TRUE(rig.host.change("other").ok());
	EXPECT_EQ(rig.host.params().valueRef(kAmount), Value(0.5));
	EXPECT_EQ(relay.processInbox(), 1u);
	EXPECT_EQ(rig.host.params().valueRef(kAmount), Value(0.9));
}

TEST(ChannelRelay, LeavesAMessageThatCarriesNoPreset)
{
	Rig rig;
	ChannelRelayExtension relay(rig.mailbox, quietSettings());
	ASSERT_TRUE(relay.load(rig.host, 0));
	const ChannelInstanceRecord self = relay.record();
	ASSERT_TRUE(rig.mailbox->enqueue(PlistValue("no preset"), self.pluginUuid, self.instanceId, self.processId, "companion", "Unreadable").ok());
	relay.heartbeat();
	EXPECT_EQ(relay.pendingCount(), 0u);
	EXPECT_EQ(relay.processInbox(), 0u);
	EXPECT_EQ(rig.mailbox->inbox(self.pluginUuid).size(), 1u);
}

TEST(ChannelRelay, PublishesACaptureToTheOutbox)
{
	Rig rig;
	ChannelRelayExtension relay(rig.mailbox, quietSettings());
	ASSERT_TRUE(relay.load(rig.host, 0));
	rig.host.params().valueRef(kAmount) = Value(0.25);
	ChannelMessage message;
	ASSERT_TRUE(relay.publishCapture("Snapshot", true, &message).ok());
	const std::vector<ChannelMessage> outbox = rig.mailbox->outbox();
	ASSERT_EQ(outbox.size(), 1u);
	EXPECT_EQ(outbox[0].id, message.id);
	EXPECT_EQ(outbox[0].name, "Snapshot");
	EXPECT_EQ(outbox[0].instanceId, "com.test.relay#1");
	Preset published;
	ASSERT_TRUE(channelPreset(outbox[0], published).ok());
	EXPECT_EQ(published.values.at(kAmount), Value(0.25));
}

TEST(ChannelRelay, IsUnavailableWithoutAWritableMailbox)
{
	Rig rig;
	ChannelRelayExtension none(nullptr, quietSettings());
	ASSERT_TRUE(none.load(rig.host, 0));
	EXPECT_EQ(none.status(), ChannelLinkStatus::Unavailable);
	EXPECT_EQ(none.publishCapture("x", false).code(), ErrorCode::Unsupported);
	EXPECT_EQ(none.processInbox(), 0u);
	none.heartbeat();
	EXPECT_EQ(none.mailbox(), nullptr);

	const std::filesystem::path blocked = freshRoot();
	std::filesystem::create_directories(blocked.parent_path());
	std::ofstream(blocked) << "a file where the folder belongs";
	FakeEffectHost other(manifest());
	ChannelRelayExtension unwritable(std::make_shared<ChannelMailbox>(blocked), quietSettings());
	ASSERT_TRUE(unwritable.load(other, 0));
	EXPECT_EQ(unwritable.status(), ChannelLinkStatus::Unavailable);
	EXPECT_FALSE(other.fakes().logService.lines.empty());
}

TEST(ChannelRelay, RefreshesTheRecordOnItsHeartbeatThread)
{
	Rig rig;
	rig.mailbox->clock = nullptr;
	ChannelSettings settings = quietSettings();
	settings.heartbeatInterval = 0.01;
	settings.presenceWindow = 60;
	auto relay = std::make_unique<ChannelRelayExtension>(rig.mailbox, settings);
	ASSERT_TRUE(relay->load(rig.host, 0));
	EXPECT_TRUE(relay->heartbeatRunning());
	const std::int64_t first = relay->record().lastSeen;
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (relay->record().lastSeen == first && std::chrono::steady_clock::now() < deadline) {
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	EXPECT_GT(relay->record().lastSeen, first);
	relay.reset();
	EXPECT_TRUE(rig.mailbox->instanceRecords().empty());
}

namespace {

ChannelSettings pickupSettings()
{
	ChannelSettings s;
	s.heartbeatInterval = 0;
	s.pickup = true;
	s.pickupInterval = 0.01;
	return s;
}

/*! A rig between two actions: parameters take writes only inside an edit block. */
struct IdleRig : Rig {
	IdleRig()
	{
		EditScope::Hooks hooks;
		hooks.begin = [this](std::string_view) {
			if (!opens) {
				return Error::make(ErrorCode::HostCall, "No edit block");
			}
			++scopes;
			host.fakes().currentPhase = Phase::EditScope;
			return Error::none();
		};
		hooks.end = [this] {
			host.fakes().currentPhase = Phase::None;
			return Error::none();
		};
		EditScope::setHooks(host.services(), hooks);
	}
	~IdleRig() { EditScope::setHooks(host.services(), {}); }

	void enqueue(double amount, const ChannelInstanceRecord& self, const char* name)
	{
		ASSERT_TRUE(mailbox->enqueue(amountPreset(amount).toPlist(), self.pluginUuid, self.instanceId, self.processId, "companion", name).ok());
	}
	double amount() { return host.params().valueRef(kAmount).toDouble(-1); }

	int scopes{0};
	bool opens{true};
};

constexpr std::chrono::milliseconds kQuiet{150};

}  // namespace

#if defined(__APPLE__) || defined(_WIN32)

TEST(ChannelPickup, AppliesAWaitingPresetWithoutACallback)
{
	IdleRig rig;
	ChannelSettings settings = pickupSettings();
	settings.undo = false;
	ChannelRelayExtension relay(rig.mailbox, settings);
	ASSERT_TRUE(relay.load(rig.host, 0));
	const ChannelInstanceRecord self = relay.record();
	rig.enqueue(0.9, self, "First");

	// The instance is not complete yet.
	EXPECT_FALSE(pumpWindowThreadUntil([&] { return rig.amount() == 0.9; }, kQuiet));
	ASSERT_TRUE(rig.host.post(EventId::AddedToDocument).ok());
	rig.host.fakes().currentPhase = Phase::None;
	EXPECT_TRUE(pumpWindowThreadUntil([&] { return rig.amount() == 0.9; }));
	EXPECT_EQ(rig.scopes, 1) << "a write outside an action needs an edit block, also without undo steps";
	EXPECT_TRUE(rig.mailbox->inbox(self.pluginUuid).empty());

	rig.enqueue(0.3, self, "Second");
	EXPECT_TRUE(pumpWindowThreadUntil([&] { return rig.amount() == 0.3; }));
	relay.stop();
}

#if defined(_WIN32)
// Resolve makes the instance on a node of the Color page away from its window thread.
TEST(ChannelPickup, AppliesToAnInstanceMadeOnAnotherThread)
{
	const WinTestHost window;
	IdleRig rig;
	ChannelRelayExtension relay(rig.mailbox, pickupSettings());
	std::thread([&] {
		ASSERT_TRUE(relay.load(rig.host, 0));
		ASSERT_TRUE(rig.host.post(EventId::AddedToDocument).ok());
	}).join();
	rig.host.fakes().currentPhase = Phase::None;
	rig.enqueue(0.9, relay.record(), "First");
	EXPECT_TRUE(pumpWindowThreadUntil([&] { return rig.amount() == 0.9; }, std::chrono::seconds(3)));
	relay.stop();
}
#endif

TEST(ChannelPickup, WaitsWhileAnActionRunsOrTheHostOpensNoEditBlock)
{
	IdleRig rig;
	ChannelRelayExtension relay(rig.mailbox, pickupSettings());
	ASSERT_TRUE(relay.load(rig.host, 0));
	ASSERT_TRUE(rig.host.post(EventId::AddedToDocument).ok());
	const ChannelInstanceRecord self = relay.record();

	rig.host.fakes().currentPhase = Phase::Render;
	rig.enqueue(0.9, self, "Waiting");
	EXPECT_FALSE(pumpWindowThreadUntil([&] { return rig.amount() == 0.9; }, kQuiet));
	rig.host.fakes().currentPhase = Phase::None;
	rig.opens = false;
	EXPECT_FALSE(pumpWindowThreadUntil([&] { return rig.amount() == 0.9; }, kQuiet));
	EXPECT_EQ(rig.mailbox->inbox(self.pluginUuid).size(), 1u) << "the message is kept";
	rig.opens = true;
	EXPECT_TRUE(pumpWindowThreadUntil([&] { return rig.amount() == 0.9; }));
	relay.stop();
}

TEST(ChannelPickup, AppliesABroadcastOnce)
{
	IdleRig rig;
	ChannelRelayExtension relay(rig.mailbox, pickupSettings());
	ASSERT_TRUE(relay.load(rig.host, 0));
	ASSERT_TRUE(rig.host.post(EventId::AddedToDocument).ok());
	rig.host.fakes().currentPhase = Phase::None;
	const ChannelInstanceRecord self = relay.record();
	ASSERT_TRUE(rig.mailbox->enqueue(amountPreset(0.9).toPlist(), self.pluginUuid, "", 0, "companion", "Everyone").ok());
	ASSERT_TRUE(pumpWindowThreadUntil([&] { return rig.amount() == 0.9; }));
	rig.host.params().valueRef(kAmount) = Value(0.6);
	// Another message changes the folder, and the broadcast is still in it.
	ASSERT_TRUE(rig.mailbox->enqueue(amountPreset(0.4).toPlist(), self.pluginUuid, "another#9", self.processId, "companion", "Theirs").ok());
	EXPECT_FALSE(pumpWindowThreadUntil([&] { return rig.amount() != 0.6; }, kQuiet));
	relay.stop();
}

TEST(ChannelPickup, AppliesAfterAnotherInstanceEndsBeforeTheWindowThreadRuns)
{
#if defined(_WIN32)
	const WinTestHost window;
#endif
	IdleRig first;
	IdleRig second;
	ChannelSettings settings = pickupSettings();
	settings.heartbeatInterval = 0.05;
	auto ends = std::make_unique<ChannelRelayExtension>(first.mailbox, settings);
	ChannelRelayExtension stays(second.mailbox, settings);
	// Resolve can make an instance away from its window thread.
	std::thread([&] {
		ASSERT_TRUE(ends->load(first.host, 0));
		ASSERT_TRUE(first.host.post(EventId::AddedToDocument).ok());
		ASSERT_TRUE(stays.load(second.host, 0));
		ASSERT_TRUE(second.host.post(EventId::AddedToDocument).ok());
	}).join();
	first.host.fakes().currentPhase = Phase::None;
	second.host.fakes().currentPhase = Phase::None;
	const auto waits = [](IdleRig& rig, ChannelRelayExtension& relay) {
		rig.enqueue(0.9, relay.record(), "Waiting");
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (relay.pendingCount() == 0 && std::chrono::steady_clock::now() < deadline) {
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
		return relay.pendingCount() == 1;
	};
	ASSERT_TRUE(waits(first, *ends));
	ASSERT_TRUE(waits(second, stays));
	ends.reset();
	EXPECT_TRUE(pumpWindowThreadUntil([&] { return second.amount() == 0.9; }));
	EXPECT_NE(first.amount(), 0.9);
	stays.stop();
}

TEST(ChannelPickup, WorkPostedBeforeTheEndFindsTheRelayGone)
{
	IdleRig rig;
	auto relay = std::make_unique<ChannelRelayExtension>(rig.mailbox, pickupSettings());
	ASSERT_TRUE(relay->load(rig.host, 0));
	ASSERT_TRUE(rig.host.post(EventId::AddedToDocument).ok());
	rig.host.fakes().currentPhase = Phase::None;
	rig.enqueue(0.9, relay->record(), "Late");
	// The relay's thread posts, and nothing pumps the window thread until the relay is destroyed.
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
	while (relay->pendingCount() == 0 && std::chrono::steady_clock::now() < deadline) {
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	ASSERT_EQ(relay->pendingCount(), 1u);
	std::this_thread::sleep_for(std::chrono::milliseconds(20));
	relay.reset();
	EXPECT_FALSE(pumpWindowThreadUntil([&] { return rig.amount() == 0.9; }, kQuiet));
}

#else

TEST(ChannelPickup, LogsOnceThatPresetsWaitForACallback)
{
	IdleRig rig;
	ChannelRelayExtension relay(rig.mailbox, pickupSettings());
	ASSERT_TRUE(relay.load(rig.host, 0));
	ASSERT_TRUE(rig.host.post(EventId::AddedToDocument).ok());
	rig.host.fakes().currentPhase = Phase::None;
	const ChannelInstanceRecord self = relay.record();
	for (const std::size_t count : {std::size_t{1}, std::size_t{2}}) {
		rig.enqueue(0.9, self, "Waiting");
		EXPECT_TRUE(pumpWindowThreadUntil([&] { return relay.pendingCount() == count; }));
		std::this_thread::sleep_for(kQuiet);
	}
	relay.stop();
	const auto& lines = rig.host.fakes().logService.lines;
	EXPECT_EQ(std::count_if(lines.begin(), lines.end(), [](const auto& line) { return line.second.find("wait for the next callback") != std::string::npos; }), 1);
	EXPECT_EQ(rig.mailbox->inbox(self.pluginUuid).size(), 2u);
}

#endif

TEST(ChannelPickup, IsOffUnlessTheEffectAsksForIt)
{
	for (const bool applies : {true, false}) {
		IdleRig rig;
		ChannelSettings settings = pickupSettings();
		// Without the property, or with an effect that applies its inbox itself.
		settings.pickup = !applies;
		settings.applyOnReceive = applies;
		ChannelRelayExtension relay(rig.mailbox, settings);
		ASSERT_TRUE(relay.load(rig.host, 0));
		ASSERT_TRUE(rig.host.post(EventId::AddedToDocument).ok());
		rig.host.fakes().currentPhase = Phase::None;
		EXPECT_FALSE(relay.heartbeatRunning());
		rig.enqueue(0.9, relay.record(), "Waiting");
		EXPECT_FALSE(pumpWindowThreadUntil([&] { return rig.amount() == 0.9; }, kQuiet));
		relay.stop();
	}
}
