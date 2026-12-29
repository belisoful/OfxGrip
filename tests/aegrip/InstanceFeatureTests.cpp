// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// What a feature keeps for an applied effect: objects, windows, and the link to a companion.
#include "../TestEnvironment.hpp"
#include "Panel.hpp"
#include "Rig.hpp"

#include <ofxgrip/adapters/aegrip/features/Channel.hpp>
#include <ofxgrip/adapters/aegrip/features/EffectWindow.hpp>
#include <ofxgrip/adapters/aegrip/features/PerInstance.hpp>
#include <ofxgrip/core/InstanceChannel.hpp>
#include <ofxgrip/core/NativeWindow.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <stdexcept>
#include <thread>

using namespace sample;

using ofxgrip::ChannelInstanceRecord;
using ofxgrip::ChannelMailbox;
using ofxgrip::ChannelMessage;
using ofxgrip::NativeView;
using ofxgrip::NativeWindow;
using ofxgrip::PlistDict;
using ofxgrip::PlistValue;
using ofxgrip::setNativeWindowFactory;
using ofxgrip::WindowRequest;
using ofxgrip::WindowSize;

namespace {

/*! An instance from a project. Its identifier is the project's until the first change. */
Instance reopened(const Instance& saved)
{
	return Instance::restore(saved.flatten(), nullptr);
}

/*! Gives an instance an identifier of its own, as the adapter does at the first change. */
void takeOwn(const EffectDeclaration& effect, Instance& instance)
{
	const std::string former = instance.id();
	instance.takeOwnId();
	ASSERT_NE(instance.id(), former);
	effect.sequenceRenamed(former, instance);
}

}  // namespace

// ---- PerInstance --------------------------------------------------------------------------------------

TEST(PerInstance, AnObjectEndsWithTheLastCopy)
{
	PerInstance<int> objects;
	objects.started("a");
	objects.started("a");
	const std::shared_ptr<int> made = objects.of("a", [] { return std::make_shared<int>(7); });
	EXPECT_EQ(objects.of("a"), made);
	EXPECT_EQ(objects.ended("a"), nullptr);
	EXPECT_EQ(objects.find("a"), made);
	EXPECT_EQ(objects.ended("a"), made);
	EXPECT_EQ(objects.find("a"), nullptr);
	EXPECT_EQ(objects.ended("a"), nullptr);
}

TEST(PerInstance, ARenameMovesTheObjectOfASingleCopy)
{
	PerInstance<int> objects;
	objects.started("a");
	const std::shared_ptr<int> made = objects.of("a");
	EXPECT_TRUE(objects.renamed("a", "b"));
	EXPECT_EQ(objects.find("a"), nullptr);
	EXPECT_EQ(objects.find("b"), made);
	EXPECT_EQ(objects.ids(), std::vector<std::string>{"b"});
	EXPECT_EQ(objects.ended("b"), made);
}

TEST(PerInstance, ARenameLeavesTheObjectWithTheOtherCopy)
{
	PerInstance<int> objects;
	objects.started("a");
	objects.started("a");
	const std::shared_ptr<int> made = objects.of("a");
	EXPECT_FALSE(objects.renamed("a", "b"));
	EXPECT_EQ(objects.find("a"), made);
	EXPECT_EQ(objects.find("b"), nullptr);
	EXPECT_NE(objects.of("b"), made);
	EXPECT_EQ(objects.ids(), (std::vector<std::string>{"a", "b"}));
}

TEST(PerInstance, ARenameToTheSameIdentifierChangesNothing)
{
	PerInstance<int> objects;
	objects.started("a");
	objects.started("a");
	const std::shared_ptr<int> made = objects.of("a");
	EXPECT_FALSE(objects.renamed("a", "a"));
	EXPECT_EQ(objects.find("a"), made);
	EXPECT_EQ(objects.ended("a"), nullptr) << "two copies are left";
	EXPECT_FALSE(objects.renamed("a", "a"));
	EXPECT_EQ(objects.ended("a"), made);
	EXPECT_FALSE(objects.renamed("b", "b"));
	EXPECT_TRUE(objects.ids().empty()) << "no copy started";
}

TEST(PerInstance, ObjectsOfUnstatedIdentifiersAreHeldToALimit)
{
	PerInstance<int> objects;
	objects.started("applied");
	const std::shared_ptr<int> applied = objects.of("applied");
	for (std::size_t i = 0; i < PerInstance<int>::kMostUnstated + 1; ++i) {
		objects.of("render " + std::to_string(i));
	}
	EXPECT_EQ(objects.all().size(), PerInstance<int>::kMostUnstated + 1);
	EXPECT_EQ(objects.find("render 0"), nullptr);
	EXPECT_NE(objects.find("render 1"), nullptr);
	EXPECT_EQ(objects.find("applied"), applied);
}

TEST(PerInstance, ThreadsShareOneObject)
{
	PerInstance<int> objects;
	std::vector<std::shared_ptr<int>> seen(8);
	std::vector<std::thread> threads;
	for (std::size_t i = 0; i < seen.size(); ++i) {
		threads.emplace_back([&, i] { seen[i] = objects.of("a"); });
	}
	for (std::thread& each : threads) {
		each.join();
	}
	for (const std::shared_ptr<int>& each : seen) {
		EXPECT_EQ(each, seen.front());
	}
}

// ---- windows -------------------------------------------------------------------------------------------------

namespace {

int gOpen = 0;
std::string gTitle;

class FakeWindow final : public NativeWindow {
public:
	FakeWindow() { ++gOpen; }
	~FakeWindow() override { --gOpen; }
	void show() override {}
	void resize(const WindowSize&, const std::optional<WindowSize>&) override {}
	void* parentView() const noexcept override { return nullptr; }
	void setContent(NativeView) override {}
};

class EffectWindowFeature : public ::testing::Test {
protected:
	void SetUp() override
	{
		gOpen = 0;
		setNativeWindowFactory([](const WindowRequest& request, std::function<void()>) -> std::unique_ptr<NativeWindow> {
			gTitle = request.title;
			return std::make_unique<FakeWindow>();
		});
	}
	void TearDown() override { setNativeWindowFactory(nullptr); }
};

}  // namespace

TEST_F(EffectWindowFeature, EachAppliedEffectHasAWindowThatEndsWithIt)
{
	std::vector<std::string> prepared;
	EffectWindow* windows = nullptr;
	const auto effect = plain([&](EffectDescriptor& descriptor) {
		windows = &descriptor.add<EffectWindow>([&](InstanceWindow&, const std::string& id) { prepared.push_back(id); });
	});
	Instance one = Instance::create(nullptr);
	Instance two = reopened(Instance::create(nullptr));
	ASSERT_FALSE(effect->sequenceCreated(one));
	ASSERT_FALSE(effect->sequenceRestored(two));
	EXPECT_EQ(windows->find(one.id()), nullptr);
	ASSERT_FALSE(windows->of(one.id())->present({320, 200}));
	ASSERT_FALSE(windows->of(two.id())->present({320, 200}));
	EXPECT_EQ(gTitle, "Plain");
	EXPECT_EQ(prepared, (std::vector<std::string>{one.id(), two.id()}));
	EXPECT_EQ(gOpen, 2);
	effect->sequenceDestroyed(one);
	EXPECT_EQ(gOpen, 1);
	takeOwn(*effect, two);
	EXPECT_TRUE(windows->of(two.id())->presented());
	effect->sequenceDestroyed(two);
	EXPECT_EQ(gOpen, 0);
}

// ---- the channel ------------------------------------------------------------------------------------------------

namespace {

/*! An effect with a channel over a folder of the test's own. */
class ChannelFeature : public ::testing::Test {
protected:
	void SetUp() override
	{
		root = std::filesystem::temp_directory_path() / ("ofxgrip-aegrip-channel-" + ofxgrip::testing::currentTestTag());
		std::error_code ignored;
		std::filesystem::remove_all(root, ignored);
		mailbox = std::make_shared<ChannelMailbox>(root);
	}
	void make(ChannelSettings settings = still())
	{
		effect = plain(
			[&](EffectDescriptor& descriptor) {
				channel = &descriptor.add<Channel>(ChannelIdentity{"UUID", "com.example.plain", "Plain", "1.2.3"}, mailbox, settings, [this](const ChannelMessage& message, ParamChange& change) {
					taken.push_back(message.name);
					if (message.name == "Broken") {
						throw std::runtime_error("a receiver's failure");
					}
					return message.name == "Bad" ? Error::make(ErrorCode::Value, "Not for this effect") : change.set(amount, 5.0);
				});
			},
			[&](ParamDeclarations& params) { amount = params.floatSlider(1, "Amount").notifies(); });
	}
	static ChannelSettings still()
	{
		ChannelSettings settings;
		settings.heartbeatInterval = 0;
		return settings;
	}
	Error send(std::string_view name, std::string_view instanceId = {}) const
	{
		return mailbox->enqueue(PlistValue(PlistDict{}), "UUID", instanceId, 0, "companion", name);
	}

	std::filesystem::path root;
	std::shared_ptr<ChannelMailbox> mailbox;
	std::shared_ptr<const EffectDeclaration> effect;
	const Channel* channel{nullptr};
	FloatSliderParam amount;
	std::vector<std::string> taken;
};

}  // namespace

TEST_F(ChannelFeature, ARecordFollowsTheEffectAndNamesTheHost)
{
	make();
	Instance instance = reopened(Instance::create(nullptr));
	const std::string former = instance.id();
	ASSERT_FALSE(effect->sequenceRestored(instance));
	ASSERT_EQ(mailbox->instanceRecords().size(), 1u);
	EXPECT_EQ(mailbox->instanceRecords()[0].instanceId, former);
	EXPECT_EQ(mailbox->instanceRecords()[0].pluginVersion, "1.2.3");
	takeOwn(*effect, instance);
	ASSERT_EQ(mailbox->instanceRecords().size(), 1u);
	EXPECT_EQ(mailbox->instanceRecords()[0].instanceId, instance.id());
	TableHost host;
	refresh(*effect, host, instance);
	const ChannelInstanceRecord record = mailbox->instanceRecords()[0];
	EXPECT_EQ(record.hostName, host.profile().native().hostName);
	EXPECT_FALSE(record.hostVersion.empty());
	EXPECT_EQ(record.timelineOut, 239);
	EXPECT_EQ(record.frameRate, 24);
	effect->sequenceDestroyed(instance);
	EXPECT_TRUE(mailbox->instanceRecords().empty());
}

TEST_F(ChannelFeature, AMessageWaitsForTheUsersNextChange)
{
	make();
	Instance instance = reopened(Instance::create(nullptr));
	const std::string former = instance.id();
	ASSERT_FALSE(send("Before"));
	ASSERT_FALSE(effect->sequenceRestored(instance));
	ASSERT_FALSE(send("To the old name", former));
	ASSERT_FALSE(send("To another", "someone else"));
	ASSERT_FALSE(send("Bad"));
	ASSERT_FALSE(send("To all"));
	channel->heartbeat();
	EXPECT_EQ(channel->pendingCount(former), 3u);
	EXPECT_TRUE(taken.empty());
	takeOwn(*effect, instance);

	TableHost host;
	ASSERT_FALSE(change(*effect, host, 1, instance));
	EXPECT_EQ(taken.size(), 3u);
	EXPECT_EQ(std::count(taken.begin(), taken.end(), "Before"), 0);
	EXPECT_EQ(std::count(taken.begin(), taken.end(), "To another"), 0);
	EXPECT_EQ(host.values[1].value.toDouble(), 5.0);
	EXPECT_EQ(channel->pendingCount(instance.id()), 0u);
	ASSERT_FALSE(change(*effect, host, 1, instance));
	EXPECT_EQ(taken.size(), 3u);
}

TEST_F(ChannelFeature, AMessageWhoseReceiverThrowsIsTakenOnce)
{
	make();
	Instance instance = Instance::create(nullptr);
	ASSERT_FALSE(effect->sequenceCreated(instance));
	ASSERT_FALSE(send("Broken", instance.id()));
	ASSERT_FALSE(send("Broken"));
	ASSERT_FALSE(send("Next"));
	TableHost host;
	ASSERT_FALSE(change(*effect, host, 1, instance));
	EXPECT_EQ(taken.size(), 3u);
	EXPECT_EQ(host.values[1].value.toDouble(), 5.0);
	ASSERT_FALSE(change(*effect, host, 1, instance));
	EXPECT_EQ(taken.size(), 3u);
}

TEST_F(ChannelFeature, ADuplicateTakesNoMessageTwice)
{
	make();
	const Instance saved = Instance::create(nullptr);
	Instance source = reopened(saved);
	ASSERT_FALSE(effect->sequenceRestored(source));
	ASSERT_FALSE(send("To all"));
	TableHost host;
	ASSERT_FALSE(change(*effect, host, 1, source));
	Instance duplicate = reopened(source);
	ASSERT_FALSE(effect->sequenceRestored(duplicate));
	takeOwn(*effect, duplicate);
	ASSERT_FALSE(change(*effect, host, 1, duplicate));
	EXPECT_EQ(taken.size(), 1u);
	EXPECT_EQ(mailbox->instanceRecords().size(), 2u);
	EXPECT_NE(channel->record(source.id()).instanceId, channel->record(duplicate.id()).instanceId);
}

TEST_F(ChannelFeature, ARenameToTheSameIdentifierKeepsTheLink)
{
	make();
	const Instance saved = Instance::create(nullptr);
	Instance one = reopened(saved);
	Instance two = reopened(saved);
	ASSERT_FALSE(effect->sequenceRestored(one));
	ASSERT_FALSE(effect->sequenceRestored(two));
	effect->sequenceRenamed(saved.id(), two);
	EXPECT_EQ(mailbox->instanceRecords().size(), 1u);
	effect->sequenceDestroyed(two);
	EXPECT_EQ(mailbox->instanceRecords().size(), 1u) << "the first copy is left";
	effect->sequenceDestroyed(one);
	EXPECT_TRUE(mailbox->instanceRecords().empty());
}

TEST_F(ChannelFeature, ACompanionWakesAnEffectThroughTheHost)
{
	int received = 0;
	std::string name;
	EffectRig rig(plainMaker(
		[&, box = mailbox](EffectDescriptor& descriptor) {
			descriptor.add<Channel>(ChannelIdentity{"UUID", "com.example.plain", "Plain", "1.2.3"}, box, still(), [&](const ChannelMessage& message, ParamChange& change) {
				++received;
				name = message.name;
				return change.set(FloatSliderParam{1}, 5.0);
			});
		},
		[](ParamDeclarations& params) { params.floatSlider(1, "Amount"); }));
	ASSERT_EQ(mailbox->instanceRecords().size(), 1u);
	EXPECT_TRUE(rig.flag("ofxgrip_channel", kOfxParamPropSecret, 0));
	ASSERT_FALSE(send("Preset", mailbox->instanceRecords()[0].instanceId));
	EXPECT_EQ(received, 0);
	rig.instance->setParam("ofxgrip_channel", {1});
	EXPECT_EQ(rig.instance->instanceChanged("ofxgrip_channel"), kOfxStatOK);
	EXPECT_EQ(received, 1);
	EXPECT_EQ(name, "Preset");
	EXPECT_EQ(mini::numericValue(*rig.instance, "p1"), std::vector<double>{5});
	EXPECT_EQ(mailbox->instanceRecords()[0].timelineOut, 48);
	rig.instance.reset();
	EXPECT_TRUE(mailbox->instanceRecords().empty());
}

TEST_F(ChannelFeature, AFilterLeavesAMessageForLater)
{
	make();
	bool open = false;
	const_cast<Channel*>(channel)->filter = [&](const ChannelMessage&) { return open; };
	Instance instance = Instance::create(nullptr);
	ASSERT_FALSE(effect->sequenceCreated(instance));
	ASSERT_FALSE(send("Later", instance.id()));
	TableHost host;
	ASSERT_FALSE(change(*effect, host, 1, instance));
	EXPECT_TRUE(taken.empty());
	EXPECT_EQ(channel->pendingCount(instance.id()), 1u);
	open = true;
	ASSERT_FALSE(change(*effect, host, 1, instance));
	EXPECT_EQ(taken, std::vector<std::string>{"Later"});
}

TEST_F(ChannelFeature, ThePresenceOfACompanionShowsInTheStatus)
{
	make();
	Instance instance = Instance::create(nullptr);
	ASSERT_FALSE(effect->sequenceCreated(instance));
	EXPECT_EQ(channel->status(), ChannelLinkStatus::Idle);
	ASSERT_FALSE(mailbox->writeCompanionPresence("com.example.companion", "1"));
	EXPECT_EQ(channel->status(), ChannelLinkStatus::Connected);
	EXPECT_EQ(channel->statusText(), "Companion link: connected");
	ChannelMessage sent;
	ASSERT_FALSE(channel->publish(instance.id(), PlistValue(PlistDict{}), "Mine", &sent));
	ASSERT_EQ(mailbox->outbox().size(), 1u);
	EXPECT_EQ(mailbox->outbox()[0].instanceId, instance.id());
}

TEST_F(ChannelFeature, WithoutAMailboxTheLinkIsUnavailable)
{
	mailbox = nullptr;
	make();
	Instance instance = Instance::create(nullptr);
	ASSERT_FALSE(effect->sequenceCreated(instance));
	TableHost host;
	ASSERT_FALSE(change(*effect, host, 1, instance));
	EXPECT_EQ(channel->status(), ChannelLinkStatus::Unavailable);
	EXPECT_EQ(channel->publish(instance.id(), {}, "Mine").code(), ErrorCode::Unsupported);
	channel->heartbeat();
	effect->sequenceDestroyed(instance);
}

TEST_F(ChannelFeature, OneThreadBeatsWhileAnEffectIsApplied)
{
	ChannelSettings settings;
	settings.heartbeatInterval = 0.01;
	make(settings);
	EXPECT_FALSE(channel->heartbeatRunning());
	Instance one = Instance::create(nullptr);
	Instance two = Instance::create(nullptr);
	ASSERT_FALSE(effect->sequenceCreated(one));
	ASSERT_FALSE(effect->sequenceCreated(two));
	EXPECT_TRUE(channel->heartbeatRunning());
	ASSERT_FALSE(send("Waits", one.id()));
	for (int i = 0; i < 1000 && channel->pendingCount(one.id()) == 0; ++i) {
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	EXPECT_EQ(channel->pendingCount(one.id()), 1u);
	effect->sequenceDestroyed(one);
	EXPECT_TRUE(channel->heartbeatRunning());
	effect->sequenceDestroyed(two);
	EXPECT_FALSE(channel->heartbeatRunning());
}
