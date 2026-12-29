// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Sample.hpp"

#include <gtest/gtest.h>

using namespace sample;

namespace {

RenderInfo frameAt(std::int64_t frame)
{
	RenderInfo info;
	info.time = *HostTime::ofFrame(frame, info.frameRate);
	info.requested = {50, 20, 150, 80};
	info.layerWidth = 200;
	info.layerHeight = 100;
	return info;
}

Result<std::shared_ptr<const RenderSnapshot>> run(const Declared& sample, PreRenderHost& host, const Instance* instance = nullptr)
{
	const Instance fresh = Instance::create(sample.declaration->descriptor().sequenceType);
	return PreRender::run(*sample.declaration, (instance != nullptr ? *instance : fresh).view(), frameAt(12), host);
}

/*! The developer message of a pre-render that misuses the API. */
std::string misuseOf(const std::function<Error(const Everything&, PreRender&)>& pre)
{
	TableHost host;
	try {
		(void)run(declare(pre), host);
	} catch (const OfxGripException& failure) {
		return failure.error().developerMessage();
	}
	return "nothing thrown";
}

}  // namespace

TEST(PreRender, TheDefaultPassesTheRequestedInput)
{
	TableHost host;
	const auto snapshot = run(declare(), host);
	ASSERT_TRUE(snapshot.ok());
	EXPECT_EQ(snapshot.value()->result(), (PixelRect{50, 20, 150, 80}));
	EXPECT_EQ(snapshot.value()->largestResult(), (PixelRect{0, 0, 200, 100}));
	EXPECT_EQ(host.checkouts, std::vector<ParameterId>{kParameterIdRoot});
	EXPECT_EQ(snapshot.value()->info().frame(), 12);
}

TEST(PreRender, TheSnapshotHoldsEveryValueAtTheFrame)
{
	const Declared sample = declare();
	const Everything& effect = *sample.effect;
	TableHost host;
	host.values[1] = {Value(25.0), nullptr};
	host.values[11] = {{}, std::make_shared<const Gradient>(Gradient{4, 5})};
	const auto made = run(sample, host);
	ASSERT_TRUE(made.ok());
	const RenderSnapshot& snapshot = *made.value();
	host.values.clear();
	EXPECT_EQ(snapshot.value(effect.radius), 25);
	EXPECT_EQ(snapshot.value(effect.count), 3);
	EXPECT_EQ(snapshot.value(effect.angle), 45);
	EXPECT_FALSE(snapshot.value(effect.invert));
	EXPECT_EQ(snapshot.entry(effect.mode), "hard");
	EXPECT_EQ(snapshot.value(effect.tint), (RGB{1, 0.5, 0}));
	EXPECT_EQ(snapshot.value(effect.center), (Point2D{100, 50}));
	EXPECT_EQ(snapshot.value(effect.gradient), (Gradient{4, 5}));
	for (const HostTime& time : host.times) {
		EXPECT_EQ(time, snapshot.info().time);
	}
	EXPECT_THROW((void)snapshot.value(AngleParam{500}), OfxGripException);
	EXPECT_THROW((void)snapshot.value(ArbitraryParam<Note>{11}), OfxGripException);
}

TEST(PreRender, LayersCarryTheirRequestAndTheirAnswer)
{
	const Declared sample = declare([](const Everything& effect, PreRender& pre) {
		const double radius = pre.value(effect.radius);
		pre.request(Everything::kSource, pre.requested().grownBy(radius));
		EXPECT_FALSE(pre.request(Everything::kMatte, effect.matte, pre.requested()).connected);
		pre.resultFrom(Everything::kSource, radius);
		return Error::none();
	});
	TableHost host;
	host.matteConnected = false;
	const auto snapshot = run(sample, host);
	ASSERT_TRUE(snapshot.ok());
	EXPECT_EQ(snapshot.value()->result(), (PixelRect{50, 20, 150, 80}));
	EXPECT_EQ(snapshot.value()->largestResult(), (PixelRect{-10, -10, 210, 110}));
	EXPECT_EQ(host.checkouts, (std::vector<ParameterId>{kParameterIdRoot, 9}));
	EXPECT_EQ(snapshot.value()->layer(Everything::kSource)->area, (PixelRect{40, 10, 160, 90}));
	EXPECT_EQ(snapshot.value()->layer(LayerRequest{3}), nullptr);
	EXPECT_EQ(snapshot.value()->layers().size(), 2U);
}

TEST(PreRender, KeptValuesAndInstanceDataReachTheRender)
{
	const Declared sample = declare([](const Everything&, PreRender& pre) {
		pre.keep(std::string("worked out ") + pre.instanceData<Note>().text);
		pre.setResult(pre.requested(), pre.info().layerRect());
		return Error::none();
	});
	Instance instance = Instance::create(sample.declaration->descriptor().sequenceType);
	instance.edit<Note>().text = "early";
	TableHost host;
	const auto snapshot = run(sample, host, &instance);
	ASSERT_TRUE(snapshot.ok());
	instance.edit<Note>().text = "late";
	EXPECT_EQ(snapshot.value()->kept<std::string>(), "worked out early");
	EXPECT_EQ(snapshot.value()->instanceData<Note>().text, "early");
	EXPECT_EQ(snapshot.value()->instanceId(), instance.id());
	EXPECT_THROW((void)snapshot.value()->kept<int>(), OfxGripException);
	EXPECT_THROW((void)snapshot.value()->instanceData<Gradient>(), OfxGripException);
}

TEST(PreRender, DeclaredIntentOpensOtherTimes)
{
	const Declared sample = declare(
		[](const Everything& effect, PreRender& pre) {
			const HostTime before(0, 1);
			EXPECT_EQ(pre.valueAt(effect.radius, before), 10);
			EXPECT_EQ(pre.valueAt(effect.gradient, before), Gradient{});
			pre.request(Everything::kSource, pre.requested(), before);
			pre.resultFrom(Everything::kSource);
			return Error::none();
		},
		[](EffectDescriptor& descriptor) {
			descriptor.readsOtherTimes = true;
		});
	TableHost host;
	const auto snapshot = run(sample, host);
	ASSERT_TRUE(snapshot.ok());
	EXPECT_EQ(snapshot.value()->layers().front().time, HostTime(0, 1));
}

TEST(PreRender, MisuseIsNamed)
{
	EXPECT_EQ(misuseOf([](const Everything&, PreRender&) { return Error::none(); }), "preRender stated no output. Call resultFrom or setResult");
	EXPECT_EQ(misuseOf([](const Everything&, PreRender& pre) { pre.resultFrom(Everything::kSource); return Error::none(); }), "resultFrom names a layer that is not requested");
	EXPECT_EQ(misuseOf([](const Everything&, PreRender& pre) { pre.request(LayerRequest{0}, pre.requested()); return Error::none(); }), "a layer request has a number below 1");
	EXPECT_EQ(misuseOf([](const Everything&, PreRender& pre) {
		          pre.request(Everything::kSource, pre.requested());
		          pre.request(Everything::kSource, pre.requested());
		          return Error::none();
	          }),
	          "the layer request 1 is made twice");
	EXPECT_EQ(misuseOf([](const Everything&, PreRender& pre) { pre.request(Everything::kSource, LayerParam{500}, pre.requested()); return Error::none(); }),
	          "the layer parameter 500 is not declared");
	EXPECT_EQ(misuseOf([](const Everything&, PreRender& pre) { pre.setResult(pre.requested(), {}); return Error::none(); }),
	          "the largest output does not contain the output of this request");
	EXPECT_EQ(misuseOf([](const Everything& effect, PreRender& pre) { (void)pre.valueAt(effect.radius, HostTime(9, 1)); return Error::none(); }),
	          "the effect reads another time, and its descriptor does not state readsOtherTimes");
}

TEST(PreRender, ACompositionGivesNothingAndAnUndeclaredReadIsRefused)
{
	const auto reads = [](const Everything&, PreRender& pre) {
		EXPECT_FALSE(pre.camera(pre.info().time));
		EXPECT_TRUE(pre.lights(pre.info().time).empty());
		EXPECT_FALSE(pre.clip());
		pre.setResult(pre.requested(), pre.info().layerRect());
		return Error::none();
	};
	TableHost host;
	EXPECT_TRUE(run(declare(reads, [](EffectDescriptor& descriptor) { descriptor.readsCamera = descriptor.readsLights = descriptor.readsClip = true; }), host).ok());
	EXPECT_EQ(misuseOf([](const Everything&, PreRender& pre) { (void)pre.camera(pre.info().time); return Error::none(); }),
	          "the effect reads the composition's camera, and its descriptor does not state readsCamera");
	EXPECT_EQ(misuseOf([](const Everything&, PreRender& pre) { (void)pre.lights(pre.info().time); return Error::none(); }),
	          "the effect reads the composition's lights, and its descriptor does not state readsLights");
	EXPECT_EQ(misuseOf([](const Everything&, PreRender& pre) { (void)pre.clip(); return Error::none(); }),
	          "the effect reads its clip, and its descriptor does not state readsClip");
}

TEST(PreRender, HostErrorsAndCancellationComeBackAsErrors)
{
	TableHost host;
	host.readError = Error::cancelled();
	const auto cancelled = run(declare(), host);
	EXPECT_TRUE(cancelled.error().isCancellation());
	host.readError = Error::none();
	const auto refused = run(declare([](const Everything&, PreRender&) { return Error::make(ErrorCode::Render, "a", "b"); }), host);
	EXPECT_EQ(refused.error().code(), ErrorCode::Render);
}

TEST(RenderSnapshot, TheDigestFollowsTheNamedValuesOnly)
{
	const Declared sample = declare();
	const Everything& effect = *sample.effect;
	const auto digest = [&](double radius, double angle, double start) {
		TableHost host;
		host.values[1] = {Value(radius), nullptr};
		host.values[6] = {Value(angle), nullptr};
		host.values[11] = {{}, std::make_shared<const Gradient>(Gradient{start, 1})};
		return run(sample, host).value()->digestOf(effect.radius, effect.gradient);
	};
	EXPECT_EQ(digest(1, 2, 0), digest(1, 3, 0));
	EXPECT_NE(digest(1, 2, 0), digest(2, 2, 0));
	EXPECT_NE(digest(1, 2, 0), digest(1, 2, 0.5));
}
