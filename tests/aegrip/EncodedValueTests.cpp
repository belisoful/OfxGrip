// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The framework's values as arbitrary parameters.
#include "Rig.hpp"

#include <ofxgrip/adapters/aegrip/EncodedValue.hpp>

using namespace sample;

namespace {

template <typename V>
V throughBytes(const V& value)
{
	const ofxgrip::FlatTypeOf<V> type;
	const auto back = type.unflatten(type.flatten(&value));
	EXPECT_TRUE(back.ok());
	return back.ok() ? *static_cast<const V*>(back.value().get()) : V{};
}

GradientData twoColors(RGB first)
{
	std::vector<ofxgrip::GradientStop> stops = GradientValue().data.stops();
	stops.front().color = {first.r, first.g, first.b, 1};
	return GradientData(std::move(stops));
}

}  // namespace

TEST(EncodedValue, TheBytesAndTheTextGiveTheValueBack)
{
	const GradientValue ramp(twoColors({1, 0, 0}));
	EXPECT_NE(ramp, GradientValue());
	EXPECT_EQ(throughBytes(ramp), ramp);
	GradientValue read;
	ASSERT_TRUE(GradientValue::fromText(ramp.toText(), read));
	EXPECT_EQ(read, ramp);

	HistogramValue levels;
	levels.data.channel(ofxgrip::HistogramChannel::RGB).whiteIn = 0.5;
	EXPECT_EQ(throughBytes(levels), levels);
	EXPECT_EQ(throughBytes(CurvesValue()), CurvesValue());
	EXPECT_EQ(throughBytes(TrackerValue()), TrackerValue());
}

TEST(EncodedValue, DamagedBytesAreRefused)
{
	const ofxgrip::FlatTypeOf<GradientValue> type;
	const GradientValue value;
	Bytes bytes = type.flatten(&value);
	bytes.resize(bytes.size() - 3);
	EXPECT_FALSE(type.unflatten(bytes).ok());
}

TEST(EncodedValue, AGradientParameterReachesTheRenderAndSurvivesASave)
{
	auto seen = std::make_shared<GradientValue>();
	auto ramp = std::make_shared<GradientParam>();
	Rig rig([=](Probe& probe) {
		probe.more = [=](ParamDeclarations& params) { *ramp = params.arbitrary<GradientValue>(30, "Ramp"); };
		probe.change = [=](const Probe&, ParamChange& change) { return change.set(*ramp, twoColors({0, 1, 0})); };
		probe.work = [=](const Probe&, const RenderFrame& frame) {
			*seen = frame.value(*ramp);
			return frame.copy(Effect::kInput);
		};
	});
	ASSERT_TRUE(rig.instance->render({}).ok());
	EXPECT_EQ(*seen, GradientValue());
	ASSERT_EQ(rig.instance->instanceChanged("p12"), kOfxStatOK);
	rig.reopen();
	ASSERT_TRUE(rig.instance->render({}).ok());
	EXPECT_EQ(seen->data, twoColors({0, 1, 0}));
}
