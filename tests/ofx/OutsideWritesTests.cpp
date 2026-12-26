// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Values a native effect sets outside an action, on a host that leaves them out of the saved project
// (Q-RESOLVE-047). `PluginTests.cpp` covers a manifest-based effect.
#include "FeatureRig.hpp"

#include <ofxgrip/ofx/effect/FileLogger.hpp>

#include <fstream>
#include <iterator>

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

class NativeOutsideWrites : public ::testing::Test {
protected:
	void start(minihost::HostOptions options = minihost::HostOptions::resolve21())
	{
		rig_ = std::make_unique<NativeRig>([this](ContextDescriptor& context) { gain_ = context.params().addDouble("gain").defaultValue(1).range(0, 10); }, std::move(options));
	}
	/*! Q-RESOLVE-045: the host takes no request for a sync before the first render. */
	void showOneFrame()
	{
		rig_->instance->setInput("Source", minihost::makeRampImage(rig_->project.width, rig_->project.height, BitDepth::Float));
		ASSERT_TRUE(rig_->instance->render(minihost::RenderRequest{}).ok());
		rig_->instance->prepareToSave();
	}
	/*! Sets the gain as a window of the plug-in does. */
	void set(double value, std::optional<Time> time = std::nullopt) const
	{
		ParamSet& params = rig_->effect().params();
		const ParamSet::Edit edit(params, "Window");
		const Error e = params.set(gain_, value, time);
		ASSERT_TRUE(e.ok()) << e.describe();
	}
	/*! The gain of an instance opened from the saved project. */
	double saved(Time time = 0) const
	{
		const std::unique_ptr<minihost::Instance> other = rig_->make([this](minihost::ParamSet& params) { rig_->instance->copySavedTo(params); });
		return other->param("gain")->numericValueAt(time).at(0);
	}

	std::unique_ptr<NativeRig> rig_;
	ParamOf<double> gain_;
};

}  // namespace

TEST_F(NativeOutsideWrites, AreInTheSavedProjectAfterTheSync)
{
	start();
	showOneFrame();
	set(2);
	set(3);
	EXPECT_DOUBLE_EQ(rig_->value("gain"), 3);
	EXPECT_DOUBLE_EQ(saved(), 1) << "The host shows the value and does not save it";
	EXPECT_TRUE(rig_->instance->prepareToSave());
	EXPECT_DOUBLE_EQ(saved(), 3);
	EXPECT_FALSE(rig_->instance->prepareToSave()) << "The value is written again once";
}

TEST_F(NativeOutsideWrites, AreRepeatedInTheirOrder)
{
	start();
	showOneFrame();
	set(4, 2);
	set(6);
	const std::vector<double> shown = rig_->instance->param("gain")->numericValueAt(2);
	rig_->instance->prepareToSave();
	EXPECT_EQ(rig_->instance->param("gain")->numericValueAt(2), shown);
	EXPECT_DOUBLE_EQ(saved(2), shown.at(0));
}

TEST_F(NativeOutsideWrites, YieldToALaterChangeOfTheHost)
{
	start();
	showOneFrame();
	set(3);
	EXPECT_EQ(rig_->edit("gain", 5), kOfxStatOK);
	rig_->instance->prepareToSave();
	EXPECT_DOUBLE_EQ(rig_->value("gain"), 5);
	EXPECT_DOUBLE_EQ(saved(), 5);
	// A move of the playhead reports the parameter too, and is no change of its value.
	set(7);
	ASSERT_EQ(rig_->instance->instanceChanged("gain", 1, kOfxChangeTime), kOfxStatOK);
	rig_->instance->prepareToSave();
	EXPECT_DOUBLE_EQ(saved(), 7);
}

TEST_F(NativeOutsideWrites, YieldToALaterWriteInsideAnAction)
{
	start();
	showOneFrame();
	set(3);
	{
		const HostInstance::PhaseScope scope(Phase::InstanceChanged);
		set(8);
	}
	rig_->instance->prepareToSave();
	EXPECT_DOUBLE_EQ(rig_->value("gain"), 8);
}

TEST_F(NativeOutsideWrites, NeedNoSyncOnAHostThatSavesThem)
{
	start(minihost::HostOptions::spec());
	showOneFrame();
	set(3);
	EXPECT_FALSE(rig_->instance->prepareToSave());
	EXPECT_DOUBLE_EQ(saved(), 3);
}

TEST_F(NativeOutsideWrites, WithoutAnEditAreRefusedAndLoggedOnce)
{
	start();
	const std::filesystem::path log = defaultLogDirectory() / "com.belisoful.ofxgrip.test.feature.native.log";
	const auto refusals = [&log] {
		std::ifstream in(log);
		const std::string text((std::istreambuf_iterator<char>(in)), {});
		std::size_t count = 0;
		for (std::size_t at = text.find("A write of \"gain\" outside an action"); at != std::string::npos; at = text.find("A write of \"gain\" outside an action", at + 1)) {
			++count;
		}
		return count;
	};
	const std::size_t before = refusals();
	EXPECT_EQ(rig_->effect().params().set(gain_, 3).code(), ErrorCode::WrongPhase);
	EXPECT_EQ(rig_->effect().params().set(gain_, 4).code(), ErrorCode::WrongPhase);
	EXPECT_EQ(refusals(), before + 1);
}
