// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The channel to a companion, the action menu, the tracking pass, and replaced keyframes on a native effect,
// through the mini host.
#include <ofxgrip/ofx/features/ActionMenu.hpp>
#include <ofxgrip/ofx/features/Channel.hpp>
#include <ofxgrip/ofx/features/TrackerPass.hpp>

#include "FeatureRig.hpp"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <thread>

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

/*! An empty folder of its own for each test. */
std::filesystem::path freshRoot()
{
	static std::atomic<int> count{0};
	return std::filesystem::temp_directory_path() / ("ofxgrip-native-channel-" + std::to_string(currentProcessId()) + "-" + std::to_string(count++));
}

class ChannelFeature : public ::testing::Test {
protected:
	ChannelFeature() : mailbox(std::make_shared<ChannelMailbox>(freshRoot()))
	{
		mailbox->clock = [this] { return now.load(); };
		options.mailbox = mailbox;
		options.heartbeatInterval = 0;
		options.uuid = "test-plugin";
		options.version = "1.2.3";
	}
	void TearDown() override
	{
		rig.reset();
		EXPECT_TRUE(mailbox->instanceRecords().empty()) << "an instance left its record";
	}
	void open()
	{
		rig = std::make_unique<NativeRig>([this](ContextDescriptor& context) {
			context.params().addDouble("amount");
			context.params().addPushButton("press");
			channel = &context.add<Channel>(
				[this](ImageEffect& effect, const ChannelMessage& message) {
					taken.push_back(message.name);
					const double* value = message.payload.tryAs<double>();
					if (value == nullptr) {
						return Error::make(ErrorCode::InvalidParameter, "No number");
					}
					if (*value < 0) {
						throw std::runtime_error("negative");
					}
					return effect.params().write(effect.params().handle("amount").id, std::nullopt, Value(*value));
				},
				options);
		});
	}
	void send(double value, const std::string& name, bool everyone = false)
	{
		const ChannelInstanceRecord self = channel->record();
		now += 1;
		ASSERT_TRUE(mailbox->enqueue(PlistValue(value), self.pluginUuid, everyone ? "" : self.instanceId, everyone ? 0 : self.processId, "test", name).ok());
	}

	std::shared_ptr<ChannelMailbox> mailbox;
	std::atomic<std::int64_t> now{1'000'000};
	ChannelOptions options;
	Channel* channel{nullptr};
	std::vector<std::string> taken;
	std::unique_ptr<NativeRig> rig;
};

/*! Moves the box right by an eighth of the frame at each frame, and loses it at the third. */
class StepEngine final : public TrackerEngine {
public:
	std::optional<TrackerSample> start(const TrackerFrame&, const RectD& region, bool) override
	{
		if (region.width() <= 0) {
			return std::nullopt;
		}
		box_ = region;
		return TrackerSample{region, 0.5, 1};
	}
	std::optional<TrackerSample> track(const TrackerFrame&) override
	{
		box_ = {box_.x1 + 0.125, box_.y1, box_.x2 + 0.125, box_.y2};
		if (++frames_ == 2) {
			return std::nullopt;
		}
		return TrackerSample{box_, 0.5, 0.5f};
	}
	void reset() override {}

private:
	RectD box_;
	int frames_{0};
};

}  // namespace

// ---- the channel -------------------------------------------------------------------------------------------

TEST_F(ChannelFeature, WritesARecordOfTheInstance)
{
	open();
	const std::vector<ChannelInstanceRecord> records = mailbox->instanceRecords("test-plugin");
	ASSERT_EQ(records.size(), 1u);
	EXPECT_EQ(records[0].pluginId, "com.belisoful.ofxgrip.test.feature.native");
	EXPECT_EQ(records[0].pluginVersion, "1.2.3");
	EXPECT_EQ(records[0].processId, currentProcessId());
	EXPECT_FALSE(records[0].instanceId.empty());
	EXPECT_EQ(records[0].instanceId, channel->record().instanceId);
	EXPECT_DOUBLE_EQ(records[0].frameRate, rig->project.frameRate);
	EXPECT_TRUE(rig->instance->param(kChannelNudgeParameterKey) != nullptr);
	EXPECT_TRUE(rig->secret(kChannelNudgeParameterKey));

	EXPECT_EQ(channel->status(), ChannelLinkStatus::Idle);
	ASSERT_TRUE(mailbox->writeCompanionPresence("test", "1").ok());
	EXPECT_EQ(channel->status(), ChannelLinkStatus::Connected);
	EXPECT_EQ(channel->statusText(), "Companion link: connected");
	now += 60'000;
	EXPECT_EQ(channel->status(), ChannelLinkStatus::Idle);
}

TEST_F(ChannelFeature, TakesTheWaitingMessagesAtAChange)
{
	open();
	send(0.25, "First");
	send(0.75, "Second");
	EXPECT_TRUE(taken.empty());
	EXPECT_DOUBLE_EQ(rig->value("amount"), 0);
	channel->heartbeat();
	EXPECT_EQ(channel->pendingCount(), 2u);

	ASSERT_EQ(rig->edit(kChannelNudgeParameterKey, 1), kOfxStatOK);
	EXPECT_EQ(taken, (std::vector<std::string>{"First", "Second"}));
	EXPECT_DOUBLE_EQ(rig->value("amount"), 0.75);
	EXPECT_EQ(channel->pendingCount(), 0u);
	EXPECT_TRUE(mailbox->inbox("test-plugin").empty());
}

TEST_F(ChannelFeature, AMessageForEveryInstanceIsTakenOnceAndStays)
{
	open();
	send(0.5, "All", true);
	ASSERT_EQ(rig->instance->instanceChanged("press"), kOfxStatOK);
	ASSERT_EQ(rig->instance->instanceChanged("press"), kOfxStatOK);
	EXPECT_EQ(taken, std::vector<std::string>{"All"});
	EXPECT_EQ(mailbox->inbox("test-plugin").size(), 1u);

	// A new instance leaves the messages from before its time alone.
	rig->open();
	ASSERT_EQ(rig->instance->instanceChanged("press"), kOfxStatOK);
	EXPECT_EQ(taken.size(), 1u);
}

TEST_F(ChannelFeature, AFailedMessageDoesNotComeBack)
{
	open();
	ASSERT_TRUE(mailbox->enqueue(PlistValue(std::string("text")), "test-plugin", channel->record().instanceId, currentProcessId(), "test", "Text").ok());
	send(-1, "Negative");
	send(0.5, "Good");
	ASSERT_EQ(rig->instance->instanceChanged("press"), kOfxStatOK);
	EXPECT_EQ(taken.size(), 3u);
	EXPECT_DOUBLE_EQ(rig->value("amount"), 0.5);
	ASSERT_EQ(rig->instance->instanceChanged("press"), kOfxStatOK);
	EXPECT_EQ(taken.size(), 3u);
}

TEST_F(ChannelFeature, TheFilterLeavesAMessageForLater)
{
	open();
	bool accepts = false;
	channel->filter = [&accepts](const ChannelMessage&) { return accepts; };
	send(0.5, "Later");
	ASSERT_EQ(rig->instance->instanceChanged("press"), kOfxStatOK);
	EXPECT_TRUE(taken.empty());
	EXPECT_EQ(channel->pendingCount(), 1u);
	accepts = true;
	ASSERT_EQ(rig->instance->instanceChanged("press"), kOfxStatOK);
	EXPECT_EQ(taken.size(), 1u);
}

TEST_F(ChannelFeature, PublishesToTheOutbox)
{
	open();
	ChannelMessage sent;
	ASSERT_TRUE(channel->publish(PlistValue(0.5), "Settings", &sent).ok());
	const std::vector<ChannelMessage> outbox = mailbox->outbox();
	ASSERT_EQ(outbox.size(), 1u);
	EXPECT_EQ(outbox[0].id, sent.id);
	EXPECT_EQ(outbox[0].name, "Settings");
}

TEST_F(ChannelFeature, TheThreadRefreshesTheRecord)
{
	options.heartbeatInterval = 0.01;
	open();
	now = 2'000'000;
	for (int i = 0; i < 500 && mailbox->instanceRecords("test-plugin").at(0).lastSeen != now; ++i) {
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	EXPECT_EQ(mailbox->instanceRecords("test-plugin").at(0).lastSeen, now);
}

TEST_F(ChannelFeature, AnUnwritableFolderLeavesTheEffectWorking)
{
	const std::filesystem::path file = freshRoot();
	{
		std::ofstream(file) << "not a folder";
	}
	options.mailbox = std::make_shared<ChannelMailbox>(file);
	open();
	EXPECT_EQ(channel->status(), ChannelLinkStatus::Unavailable);
	EXPECT_EQ(rig->instance->instanceChanged("press"), kOfxStatOK);
}

// ---- the action menu ----------------------------------------------------------------------------------------

TEST(ActionMenuFeature, RunsTheRowAndShowsItsTitleAgain)
{
	std::vector<std::size_t> picked;
	NativeRig rig([&picked](ContextDescriptor& context) {
		context.params().addDouble("amount");
		context.add<ActionMenu>("looks", "Looks", std::vector<std::string>{"Apply a Look", "Neutral", "Faded"}, [&picked](ImageEffect& effect, std::size_t row) {
			picked.push_back(row);
			return effect.params().write(effect.params().handle("amount").id, std::nullopt, Value(static_cast<double>(row) / 4));
		});
	});
	ASSERT_EQ(rig.edit("looks", 2), kOfxStatOK);
	EXPECT_EQ(picked, std::vector<std::size_t>{2});
	EXPECT_DOUBLE_EQ(rig.value("amount"), 0.5);
	EXPECT_DOUBLE_EQ(rig.value("looks"), 0);
	ASSERT_EQ(rig.edit("looks", 0), kOfxStatOK);
	ASSERT_EQ(rig.edit("amount", 0.1), kOfxStatOK);
	EXPECT_EQ(picked.size(), 1u);
}

// ---- keyframes -----------------------------------------------------------------------------------------------

TEST(ParamKeys, SetKeysReplacesEveryKeyframe)
{
	Error animated, fixed;
	std::vector<std::pair<Time, Point2D>> keys{{0, {1, 2}}, {5, {3, 4}}};
	class Press final : public Component {
	public:
		explicit Press(std::function<void(ImageEffect&)> work) : work_(std::move(work)) {}
		Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override
		{
			if (change.name == "press") {
				work_(effect);
			}
			return Error::none();
		}

	private:
		std::function<void(ImageEffect&)> work_;
	};
	NativeRig rig([&](ContextDescriptor& context) {
		const ParamOf<Point2D> center = context.params().addDouble2D("center");
		const ParamOf<double> still = context.params().addDouble("still").animates(false);
		context.params().addPushButton("press");
		context.add<Press>([&animated, &fixed, &keys, center, still](ImageEffect& effect) {
			animated = effect.params().setKeys(center, keys);
			fixed = effect.params().setKeys(still, {{0, 0.5}});
		});
	});
	ASSERT_EQ(rig.instance->instanceChanged("press"), kOfxStatOK);
	EXPECT_TRUE(animated.ok()) << animated.describe();
	EXPECT_EQ(fixed.code(), ErrorCode::Unsupported);
	EXPECT_EQ(rig.instance->param("center")->keyTimes(), (std::vector<Time>{0, 5}));
	EXPECT_EQ(rig.instance->param("center")->numericValueAt(5), (std::vector<double>{3, 4}));

	keys = {{2, {7, 8}}};
	ASSERT_EQ(rig.instance->instanceChanged("press"), kOfxStatOK);
	EXPECT_EQ(rig.instance->param("center")->keyTimes(), std::vector<Time>{2});
	keys.clear();
	ASSERT_EQ(rig.instance->instanceChanged("press"), kOfxStatOK);
	EXPECT_TRUE(rig.instance->param("center")->keyTimes().empty());
}

// ---- the tracking pass ----------------------------------------------------------------------------------------

class TrackerPassFeature : public ::testing::Test {
protected:
	void SetUp() override
	{
		setTrackerEngineFactory([](TrackerLevel) -> std::unique_ptr<TrackerEngine> { return std::make_unique<StepEngine>(); });
	}
	void TearDown() override { setTrackerEngineFactory(nullptr); }
	static Error run(TrackerPass& pass, int frames)
	{
		const auto image = minihost::makeRampImage(8, 4, BitDepth::Float);
		for (int i = 0; i < frames; ++i) {
			Bytes record;
			bool store = false;
			if (Error e = pass.analyze(image->view(), 10 + i, i, record, store)) {
				return e;
			}
		}
		return Error::none();
	}
};

TEST_F(TrackerPassFeature, FollowsTheRegion)
{
	const RectD extent{10, 0, 18, 4};
	ObjectTrackerData data;
	data.initialBox = trackerRegion({14, 1}, {12, 3}, extent);
	EXPECT_NEAR(data.initialBox.x1, 0.25, 1e-12);
	EXPECT_NEAR(data.initialBox.x2, 0.5, 1e-12);
	EXPECT_NEAR(data.initialBox.y1, 0.25, 1e-12);
	data.shape = TrackerShape::Quadrilateral;
	TrackerPass pass(data);
	ASSERT_TRUE(run(pass, 4).ok());
	EXPECT_EQ(pass.data().sampleFrames(), (std::vector<int>{0, 1, 3}));

	const std::vector<std::pair<Time, Point2D>> centers = pass.centers(extent);
	ASSERT_EQ(centers.size(), 4u);
	const double expected[] = {13, 14, 14, 16};
	for (std::size_t i = 0; i < centers.size(); ++i) {
		EXPECT_DOUBLE_EQ(centers[i].first, 10.0 + static_cast<double>(i));
		EXPECT_NEAR(centers[i].second.x, expected[i], 1e-9) << i;
		EXPECT_NEAR(centers[i].second.y, 2, 1e-9);
	}
	const std::vector<std::pair<Time, double>> angles = pass.angles();
	ASSERT_EQ(angles.size(), 4u);
	EXPECT_NEAR(angles[3].second, 28.6478897565, 1e-6);
}

TEST_F(TrackerPassFeature, ReportsARegionItCannotStartWith)
{
	ObjectTrackerData data;
	data.initialBox = {0.5, 0.5, 0.5, 0.5};
	TrackerPass pass(data);
	EXPECT_EQ(run(pass, 2).code(), ErrorCode::Unsupported);
	EXPECT_TRUE(pass.centers({0, 0, 8, 4}).empty());
}
