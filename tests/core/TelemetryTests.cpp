// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Telemetry.hpp>

#include "FakeServices.hpp"

#include <gtest/gtest.h>

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

struct Sent {
	std::string measurementId;
	std::string event;
	std::map<std::string, Value> parameters;
};

class RecordingSink final : public TelemetrySink {
public:
	void log(std::string_view measurementId, std::string_view event, const std::map<std::string, Value>& parameters) override
	{
		sent.push_back(Sent{std::string(measurementId), std::string(event), parameters});
	}
	std::vector<Sent> sent;
};

EffectManifest manifest()
{
	EffectManifest m;
	m.identity.ofxId = "com.test.telemetry";
	m.identity.uuid = "6B1D7E0C-0000-4000-8000-000000000001";
	m.identity.name = "Telemetry";
	m.parameters.push_back(ParameterSpec::floatParam(1, "gain", "Gain", 1.0, 0, 10));
	return m;
}

}  // namespace

TEST(Telemetry, PatternsMatchWithStarAndQuestionMark)
{
	EXPECT_TRUE(TelemetryExtension::matchesPattern("*", ""));
	EXPECT_TRUE(TelemetryExtension::matchesPattern("Api*", "ApiSetValue"));
	EXPECT_TRUE(TelemetryExtension::matchesPattern("*Value", "ApiGetValue"));
	EXPECT_TRUE(TelemetryExtension::matchesPattern("A?i*Va?ue", "ApiSetValue"));
	EXPECT_TRUE(TelemetryExtension::matchesPattern("*Set*", "ApiSetRangePre"));
	EXPECT_FALSE(TelemetryExtension::matchesPattern("Api", "ApiSetValue"));
	EXPECT_FALSE(TelemetryExtension::matchesPattern("api*", "ApiSetValue")) << "the match is case-sensitive";
	EXPECT_FALSE(TelemetryExtension::matchesPattern("?", ""));
}

TEST(Telemetry, TheDefaultRulesLogTheLifecycleAndDenyTheRest)
{
	FakeEffectHost host(manifest());
	auto sink = std::make_shared<RecordingSink>();
	ExtensionSystem system(host);
	auto* telemetry = static_cast<TelemetryExtension*>(system.load(std::make_unique<TelemetryExtension>("G-TEST", sink)));
	ASSERT_NE(telemetry, nullptr);
	EXPECT_EQ(telemetry->measurementId(), "G-TEST");
	ASSERT_EQ(telemetry->captureRules().size(), 5u);
	EXPECT_EQ(telemetry->captureRules().back().pattern, "*");
	EXPECT_FALSE(telemetry->captureRules().back().accept);

	host.post(EventId::FinishSetup);
	host.post(EventId::Render);
	host.post(EventId::AddedToDocument);
	ApiEvent api(EventId::ApiSetValue, 1);
	host.bus().post(api);
	host.post(EventId::DestroyInstance);
	ASSERT_EQ(sink->sent.size(), 3u);
	EXPECT_EQ(sink->sent[0].event, "FinishSetup");
	EXPECT_EQ(sink->sent[0].measurementId, "G-TEST");
	EXPECT_EQ(sink->sent[0].parameters.at("Plugin UUID").as<std::string>(), "6B1D7E0C-0000-4000-8000-000000000001");
	EXPECT_EQ(sink->sent[0].parameters.at("Plugin Name").as<std::string>(), "Telemetry");
	EXPECT_EQ(sink->sent[0].parameters.count("Parameter ID"), 0u);
	EXPECT_EQ(sink->sent[1].event, "AddedToDocument");
	EXPECT_EQ(sink->sent[2].event, "DestroyInstance");
}

TEST(Telemetry, RulesRunByPriorityAndTheFirstMatchDecides)
{
	auto sink = std::make_shared<RecordingSink>();
	TelemetryExtension telemetry("G-TEST", sink);
	telemetry.setLatchInterval(0);
	const auto deny = telemetry.addCaptureEvent("-Instance*", 5);
	telemetry.addCaptureEvent("+InstanceChanged", 6);
	telemetry.addCaptureRule([](const TelemetryEvent& e) { return e.parameter == 7; }, true, 1);
	const PlainEvent plain(EventId::InstanceChanged);
	EXPECT_FALSE(telemetry.capture(TelemetryEvent{"InstanceChanged", kParameterIdNone, plain})) << "the earlier deny wins";
	EXPECT_TRUE(telemetry.capture(TelemetryEvent{"InstanceChanged", 7, plain})) << "the predicate runs first";
	EXPECT_TRUE(telemetry.removeCaptureRule(deny));
	EXPECT_FALSE(telemetry.removeCaptureRule(deny));
	EXPECT_TRUE(telemetry.capture(TelemetryEvent{"InstanceChanged", kParameterIdNone, plain}));
	EXPECT_FALSE(telemetry.capture(TelemetryEvent{"Render", kParameterIdNone, plain})) << "no match denies";
	ASSERT_EQ(sink->sent.size(), 2u);
	EXPECT_EQ(sink->sent[0].parameters.at("Parameter ID").as<int>(), 7);

	const std::vector<TelemetryExtension::CaptureRule> rules = telemetry.captureRules();
	ASSERT_EQ(rules.size(), 2u);
	EXPECT_EQ(rules[0].priority, 1);
	EXPECT_EQ(rules[1].pattern, "InstanceChanged");
}

TEST(Telemetry, TheLatchLogsTheFirstOfABurstPerParameter)
{
	FakeEffectHost host(manifest());
	auto sink = std::make_shared<RecordingSink>();
	double now = 100.0;
	ExtensionSystem system(host);
	auto* telemetry = static_cast<TelemetryExtension*>(system.load(std::make_unique<TelemetryExtension>("G-TEST", sink, [&now] { return now; })));
	ASSERT_NE(telemetry, nullptr);
	EXPECT_DOUBLE_EQ(telemetry->latchInterval(), 0.5);
	telemetry->addCaptureEvent("InstanceChanged");
	for (int step = 0; step < 10; ++step) {
		host.change("gain");
		now += 0.1;
	}
	EXPECT_EQ(sink->sent.size(), 1u) << "a drag logs once";
	ChangeEvent clip(EventId::InstanceChanged, kParameterIdNone, "Source", 0, ChangeReason::UserEdited);
	host.bus().post(clip);
	EXPECT_EQ(sink->sent.size(), 2u) << "another key has its own latch";
	now += 0.5;
	host.change("gain");
	ASSERT_EQ(sink->sent.size(), 3u) << "the key reopens once idle";
	EXPECT_EQ(sink->sent[2].parameters.at("Parameter ID").as<int>(), 1);
}

TEST(Telemetry, NothingIsSentWithoutASinkOrAnIdentifier)
{
	const PlainEvent plain(EventId::FinishSetup);
	TelemetrySinks::set(nullptr);
	TelemetryExtension unsinked("G-TEST");
	unsinked.addCaptureEvent("*");
	EXPECT_FALSE(unsinked.capture(TelemetryEvent{"FinishSetup", kParameterIdNone, plain}));

	auto shared = std::make_shared<RecordingSink>();
	TelemetrySinks::set(shared);
	EXPECT_EQ(TelemetrySinks::current(), shared);
	unsinked.setLatchInterval(0);
	EXPECT_TRUE(unsinked.capture(TelemetryEvent{"FinishSetup", kParameterIdNone, plain})) << "the process sink applies";
	TelemetryExtension anonymous("", shared);
	anonymous.addCaptureEvent("*");
	EXPECT_FALSE(anonymous.capture(TelemetryEvent{"FinishSetup", kParameterIdNone, plain}));
	TelemetrySinks::set(nullptr);
	EXPECT_EQ(shared->sent.size(), 1u);
}
