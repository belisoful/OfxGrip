// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/InstanceChannel.hpp>

#include <ofxgrip/core/ChannelRelay.hpp>

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>

using namespace ofxgrip;

namespace {

std::filesystem::path freshRoot()
{
	static int counter = 0;
	const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("ofxgrip-channel-" + ofxgrip::testing::currentTestTag() + "-" + std::to_string(++counter));
	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
	return dir;
}

ChannelInstanceRecord makeRecord(std::string uuid, std::string instance, std::int64_t pid)
{
	ChannelInstanceRecord r;
	r.pluginUuid = std::move(uuid);
	r.instanceId = std::move(instance);
	r.processId = pid;
	r.pluginId = "com.test.channel";
	r.pluginName = "Channel";
	r.pluginVersion = "1.0.0";
	r.hostName = "Host";
	r.timelineIn = 10;
	r.timelineOut = 109;
	r.frameRate = 24;
	return r;
}

Preset makePreset(double amount)
{
	Preset p;
	p.name = "Sent";
	p.values[1] = Value(amount);
	p.keyframes[1] = {{0, Value(0.0)}, {12, Value(amount)}};
	p.frameRate = 24;
	return p;
}

Preset presetOf(const ChannelMessage& message)
{
	Preset out;
	const Error e = channelPreset(message, out);
	EXPECT_TRUE(e.ok()) << e.describe();
	return out;
}

}  // namespace

TEST(InstanceChannel, WritesListsAndExpiresInstanceRecords)
{
	ChannelMailbox mailbox(freshRoot());
	std::int64_t now = 1'000'000;
	mailbox.clock = [&now] { return now; };
	EXPECT_TRUE(mailbox.instanceRecords().empty());

	ChannelInstanceRecord a = makeRecord("UUID-A", "com.test.channel#1", 41);
	ASSERT_TRUE(mailbox.writeInstanceRecord(a).ok());
	EXPECT_EQ(a.lastSeen, now);
	EXPECT_EQ(a.recordName(), "41-com.test.channel_1");
	now += 5'000;
	ChannelInstanceRecord b = makeRecord("UUID-B", "com.test.other#1", 41);
	ASSERT_TRUE(mailbox.writeInstanceRecord(b).ok());

	const std::vector<ChannelInstanceRecord> all = mailbox.instanceRecords();
	ASSERT_EQ(all.size(), 2u);
	EXPECT_EQ(all[0], b);
	EXPECT_EQ(all[1], a);
	EXPECT_EQ(mailbox.instanceRecords("UUID-A"), std::vector<ChannelInstanceRecord>{a});

	// Unreadable files, records without an identity, and temporary files are skipped.
	std::ofstream(mailbox.instancesDirectory() / "junk.plist") << "not a plist";
	std::ofstream(mailbox.instancesDirectory() / "half.plist.tmp") << "x";
	PlistValue anonymous(PlistDict{{"pluginUUID", PlistValue("UUID-C")}});
	std::ofstream(mailbox.instancesDirectory() / "anonymous.plist") << writePlist(anonymous);
	EXPECT_EQ(mailbox.instanceRecords().size(), 2u);

	ChannelInstanceRecord empty;
	EXPECT_EQ(mailbox.writeInstanceRecord(empty).code(), ErrorCode::Value);

	EXPECT_FALSE(a.isStaleAfter(10, now));
	now += 8'000;
	EXPECT_TRUE(a.isStaleAfter(10, now));
	EXPECT_EQ(mailbox.removeStaleInstanceRecords(10), 1u);
	EXPECT_EQ(mailbox.instanceRecords(), std::vector<ChannelInstanceRecord>{b});
	ASSERT_TRUE(mailbox.removeInstanceRecord(b).ok());
	EXPECT_TRUE(mailbox.instanceRecords().empty());
}

TEST(InstanceChannel, ReportsTheCompanionPresence)
{
	ChannelMailbox mailbox(freshRoot());
	std::int64_t now = 50'000;
	mailbox.clock = [&now] { return now; };
	EXPECT_FALSE(mailbox.companionPresence().has_value());
	EXPECT_FALSE(mailbox.isCompanionPresent(45));
	ASSERT_TRUE(mailbox.writeCompanionPresence("com.test.companion", "2.1").ok());
	const std::optional<ChannelPresence> presence = mailbox.companionPresence();
	ASSERT_TRUE(presence.has_value());
	EXPECT_EQ(presence->identifier, "com.test.companion");
	EXPECT_EQ(presence->version, "2.1");
	EXPECT_EQ(presence->lastSeen, 50'000);
	now += 45'000;
	EXPECT_TRUE(mailbox.isCompanionPresent(45));
	now += 1;
	EXPECT_FALSE(mailbox.isCompanionPresent(45));
}

TEST(InstanceChannel, QueuesPresetsForInstancesAndTheCompanion)
{
	ChannelMailbox mailbox(freshRoot());
	std::int64_t now = 7'000;
	mailbox.clock = [&now] { return now; };

	ChannelMessage broadcast;
	ASSERT_TRUE(mailbox.enqueue(makePreset(0.5).toPlist(), "UUID-A", "", 99, "companion", "Everyone", &broadcast).ok());
	EXPECT_EQ(broadcast.processId, 0);
	EXPECT_FALSE(broadcast.addressed());
	now += 1;
	ChannelMessage mine;
	ASSERT_TRUE(mailbox.enqueue(makePreset(0.7).toPlist(), "UUID-A", "inst#1", 41, "companion", "Mine", &mine).ok());
	EXPECT_TRUE(mine.addressed());
	now += 1;
	ASSERT_TRUE(mailbox.enqueue(makePreset(0.9).toPlist(), "UUID-A", "inst#2", 41, "companion", "Other").ok());
	now += 1;
	ASSERT_TRUE(mailbox.enqueue(makePreset(0.1).toPlist(), "UUID-A", "inst#1", 77, "companion", "Other process").ok());
	ASSERT_TRUE(mailbox.enqueue(makePreset(0.3).toPlist(), "UUID-B", "", 0, "companion", "Elsewhere").ok());
	EXPECT_EQ(mailbox.enqueue(makePreset(0.3).toPlist(), "", "", 0, "companion", "Nobody").code(), ErrorCode::Value);

	const std::vector<ChannelMessage> inbox = mailbox.inbox("UUID-A", "inst#1", 41);
	ASSERT_EQ(inbox.size(), 2u);
	EXPECT_EQ(inbox[0].id, broadcast.id);
	EXPECT_EQ(inbox[1].id, mine.id);
	EXPECT_EQ(inbox[1].name, "Mine");
	EXPECT_EQ(inbox[1].sender, "companion");
	EXPECT_EQ(inbox[1].date, 7'001);
	EXPECT_EQ(presetOf(inbox[1]), makePreset(0.7));
	EXPECT_EQ(inbox[1].path, mine.path);
	EXPECT_EQ(mailbox.inbox("UUID-A").size(), 4u);
	EXPECT_EQ(mailbox.inbox("UUID-B").size(), 1u);

	// An unreadable message is skipped.
	std::ofstream(mailbox.inboxDirectory("UUID-A") / "broken.plist") << writePlist(PlistValue(PlistDict{{"id", PlistValue("x")}}));
	EXPECT_EQ(mailbox.inbox("UUID-A").size(), 4u);

	ChannelMessage published;
	ASSERT_TRUE(mailbox.publish(makePreset(0.2).toPlist(), "UUID-A", "inst#1", "Captured", &published).ok());
	EXPECT_EQ(published.kind, kChannelMessageExport);
	EXPECT_EQ(published.processId, currentProcessId());
	const std::vector<ChannelMessage> outbox = mailbox.outbox();
	ASSERT_EQ(outbox.size(), 1u);
	EXPECT_EQ(presetOf(outbox[0]), makePreset(0.2));
	EXPECT_EQ(mailbox.publish(makePreset(0.2).toPlist(), "", "", "x").code(), ErrorCode::Value);

	ASSERT_TRUE(mailbox.remove(mine).ok());
	EXPECT_TRUE(mailbox.remove(mine).ok());
	EXPECT_EQ(mailbox.remove(ChannelMessage{}).code(), ErrorCode::Value);
	EXPECT_EQ(mailbox.inbox("UUID-A", "inst#1", 41).size(), 1u);
	EXPECT_EQ(mailbox.removeAllMessages(), 6u);  // three in A's inbox, the broken file, B's, the outbox
	EXPECT_TRUE(mailbox.inbox("UUID-A").empty());
	EXPECT_TRUE(mailbox.outbox().empty());
}

TEST(InstanceChannel, ReportsAFolderItCannotWrite)
{
	const std::filesystem::path root = freshRoot();
	std::filesystem::create_directories(root.parent_path());
	std::ofstream(root) << "a file where the folder belongs";
	ChannelMailbox mailbox(root);
	ChannelInstanceRecord record = makeRecord("UUID-A", "inst#1", 1);
	EXPECT_EQ(mailbox.writeInstanceRecord(record).code(), ErrorCode::Failed);
	EXPECT_EQ(mailbox.writeCompanionPresence("c", "1").code(), ErrorCode::Failed);
	EXPECT_TRUE(mailbox.instanceRecords().empty());
	EXPECT_FALSE(mailbox.isCompanionPresent(10));
	EXPECT_GT(currentProcessId(), 0);
	EXPECT_GT(channelNow(), 0);
}

TEST(InstanceChannel, ReadsATimelineSizeFromAFileName)
{
	ChannelTimelineSize size;
	ASSERT_TRUE(ChannelTimelineSize::fromStem("4242-1920x1080", size));
	EXPECT_EQ(size, (ChannelTimelineSize{4242, 1920, 1080}));
	EXPECT_EQ(size.stem(), "4242-1920x1080");
	for (const char* bad : {"", "4242", "4242-1920", "4242-x1080", "4242-1920x", "0-1920x1080", "4242-0x1080", "4242-1920x-1", "a-1920x1080", "4242-1920x1080x2", "4242-19 20x1080"}) {
		EXPECT_FALSE(ChannelTimelineSize::fromStem(bad, size)) << bad;
	}
	EXPECT_EQ(size, (ChannelTimelineSize{4242, 1920, 1080}));
}

TEST(InstanceChannel, KeepsTheNewestTimelineSizeOfEachProcess)
{
	const std::filesystem::path root = freshRoot();
	ChannelMailbox mailbox(root);
	EXPECT_FALSE(mailbox.timelineSize(7).has_value());
	EXPECT_EQ(mailbox.writeTimelineSize(ChannelTimelineSize{7, 0, 1080}).code(), ErrorCode::Value);
	ASSERT_TRUE(mailbox.writeTimelineSize(ChannelTimelineSize{7, 3840, 2160}).ok());
	ASSERT_TRUE(mailbox.writeTimelineSize(ChannelTimelineSize{8, 1280, 720}).ok());
	EXPECT_EQ(mailbox.timelineSize(7), (ChannelTimelineSize{7, 3840, 2160}));
	EXPECT_EQ(mailbox.timelineSize(8), (ChannelTimelineSize{8, 1280, 720}));

	// A Resolve script states a size with an EDL export under the same name form. The newest
	// file wins, and the reader removes the older statements of that process.
	const std::filesystem::path edl = mailbox.timelineDirectory() / "7-1920x1080.edl";
	std::ofstream(edl) << "TITLE: Timeline 1\n";
	std::filesystem::last_write_time(edl, std::filesystem::file_time_type::clock::now() + std::chrono::seconds(5));
	std::ofstream(mailbox.timelineDirectory() / "notes.txt") << "not a statement";
	EXPECT_EQ(mailbox.timelineSize(7), (ChannelTimelineSize{7, 1920, 1080}));
	EXPECT_FALSE(std::filesystem::exists(mailbox.timelineDirectory() / "7-3840x2160.size"));
	EXPECT_TRUE(std::filesystem::exists(mailbox.timelineDirectory() / "notes.txt"));

	// A new statement replaces the process's earlier one.
	ASSERT_TRUE(mailbox.writeTimelineSize(ChannelTimelineSize{7, 3840, 2160}).ok());
	EXPECT_EQ(mailbox.timelineSize(7), (ChannelTimelineSize{7, 3840, 2160}));
	EXPECT_FALSE(std::filesystem::exists(edl));

	// Stale statements of other processes go; this process's statement stays at any age.
	const std::int64_t self = currentProcessId();
	ASSERT_TRUE(mailbox.writeTimelineSize(ChannelTimelineSize{self, 1920, 1080}).ok());
	const auto old = std::filesystem::file_time_type::clock::now() - std::chrono::hours(48);
	for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(mailbox.timelineDirectory())) {
		std::filesystem::last_write_time(entry.path(), old);
	}
	EXPECT_EQ(mailbox.removeStaleTimelineSizes(24 * 3600.0), 2u);
	EXPECT_EQ(mailbox.timelineSize(self), (ChannelTimelineSize{self, 1920, 1080}));
	EXPECT_FALSE(mailbox.timelineSize(8).has_value());
}

TEST(InstanceChannel, CarriesAPayloadWithoutReadingIt)
{
	const ChannelMailbox mailbox(freshRoot());
	const PlistValue payload(PlistDict{{"anything", PlistValue("at all")}});
	ASSERT_TRUE(mailbox.enqueue(payload, "UUID-A", "", 0, "companion", "Opaque").ok());
	const std::vector<ChannelMessage> inbox = mailbox.inbox("UUID-A");
	ASSERT_EQ(inbox.size(), 1u);
	EXPECT_EQ(writePlist(inbox[0].payload), writePlist(payload));

	Preset preset;
	preset.name = "Kept";
	ChannelMessage text;
	text.payload = PlistValue("no preset");
	EXPECT_FALSE(channelPreset(text, preset).ok());
	EXPECT_EQ(preset.name, "Kept");
}

#if !defined(_WIN32)
TEST(InstanceChannel, AMessageThatDoesNotFitTheDiskIsAnError)
{
	const ChannelMailbox mailbox(freshRoot());
	{
		const ofxgrip::testing::FullDisk full;
		EXPECT_FALSE(mailbox.enqueue(PlistValue(std::string(2000, 'x')), "UUID-A", "", 0, "companion", "note").ok());
	}
	EXPECT_TRUE(mailbox.inbox("UUID-A").empty());
}
#endif

TEST(InstanceChannel, AFileNestedDeeperThanTheStackIsSkipped)
{
	const ChannelMailbox mailbox(freshRoot());
	ASSERT_TRUE(mailbox.enqueue(PlistValue("hello"), "UUID-A", "", 0, "companion", "note").ok());
	std::string deep = "<plist version=\"1.0\">";
	for (int i = 0; i < 100'000; ++i) {
		deep += "<array>";
	}
	std::ofstream(mailbox.inboxDirectory("UUID-A") / "deep.plist") << deep;
	EXPECT_EQ(mailbox.inbox("UUID-A").size(), 1u);
}

TEST(InstanceChannel, TheStaleFileIsTheOneRemoved)
{
	ChannelMailbox mailbox(freshRoot());
	const std::int64_t now = 1'000'000'000;
	mailbox.clock = [] { return now; };
	ChannelInstanceRecord record = makeRecord("UUID-A", "instance", 41);
	ASSERT_TRUE(mailbox.writeInstanceRecord(record).ok());
	ChannelInstanceRecord old = record;
	old.lastSeen = 5;
	std::ofstream(mailbox.instancesDirectory() / "copy of it.plist") << writePlist(old.toPlist());
	EXPECT_EQ(mailbox.removeStaleInstanceRecords(60), 1u);
	EXPECT_EQ(mailbox.instanceRecords(), std::vector<ChannelInstanceRecord>{record});
}

TEST(InstanceChannel, ATimeFarInTheFutureIsNotPresent)
{
	ChannelMailbox mailbox(freshRoot());
	std::int64_t now = 2'000'000'000;
	mailbox.clock = [&now] { return now; };
	ASSERT_TRUE(mailbox.writeCompanionPresence("companion", "1").ok());
	ASSERT_TRUE(mailbox.enqueue(PlistValue("hello"), "UUID-A", "", 0, "companion", "note").ok());
	now = 1'000'000'000;
	EXPECT_FALSE(mailbox.isCompanionPresent(10));
	EXPECT_EQ(mailbox.removeStaleBroadcasts("UUID-A", 10), 1u);
	ChannelInstanceRecord record;
	for (const std::int64_t seen : {std::numeric_limits<std::int64_t>::min(), std::numeric_limits<std::int64_t>::max()}) {
		record.lastSeen = seen;
		EXPECT_TRUE(record.isStaleAfter(10, now));
	}
}
