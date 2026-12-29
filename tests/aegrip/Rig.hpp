// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The mini host with an AEGrip effect in it.
#pragma once

#include "../ofx/PixelRig.hpp"
#include "Sample.hpp"

#include <ofxgrip/adapters/aegrip/EntryPoint.hpp>
#include <ofxgrip/adapters/aegrip/FrameKernel.hpp>

#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace sample {

namespace mini = ofxgrip::minihost;

using ofxgrip::testing::flat;
using ofxgrip::testing::paint;
using ofxgrip::testing::Pixel;

/*! `Everything` with each hook a test's. */
struct Probe : Everything {
	std::function<Error(const Probe&, const RenderFrame&)> work;
	std::function<Error(const Probe&, ParamChange&)> change;
	std::function<Error(const Probe&, ParamAppearance&, const Instance&)> appearance;
	std::function<void(const std::string&, const Instance&)> sequence;
	std::function<void(ParamDeclarations&)> more;
	std::function<Error(Instance&, std::string&)> dialog;
	std::optional<FrameKernel> kernel;

	void declareParams(ParamDeclarations& params) override
	{
		Everything::declareParams(params);
		if (more) {
			more(params);
		}
	}
	Error render(const RenderFrame& frame) const override { return work ? work(*this, frame) : Effect::render(frame); }
	Error paramChanged(ParamChange& edit) const override { return change ? change(*this, edit) : Error::none(); }
	Error updateParamsUI(ParamAppearance& params, const Instance& instance) const override { return appearance ? appearance(*this, params, instance) : Error::none(); }
	Error options(Instance& instance, std::string& message) const override { return dialog ? dialog(instance, message) : Error::none(); }
	Error sequenceCreated(Instance& instance) const override { return tell("created", instance); }
	Error sequenceRestored(Instance& instance) const override { return tell("restored", instance); }
	void sequenceDestroyed(const Instance& instance) const override { (void)tell("destroyed", instance); }

private:
	Error tell(const char* what, const Instance& instance) const
	{
		if (sequence) {
			sequence(what, instance);
		}
		return Error::none();
	}
};

inline constexpr int kWide = 64;
inline constexpr int kHigh = 32;

/*! The mini host with one effect. */
class EffectRig {
public:
	explicit EffectRig(EffectMaker maker, mini::HostOptions options = mini::HostOptions::spec()) : host(std::move(options))
	{
		ofxgrip::PluginRegistry::instance().clear();
		project.width = kWide;
		project.height = kHigh;
		project.lastFrame = 48;
		const int index = registerEffect("com.belisoful.ofxgrip.test.aegrip", std::move(maker));
		EXPECT_EQ(host.load(ofxgrip::PluginRegistry::instance().plugin(index), "/tmp/aegrip.ofx.bundle"), kOfxStatOK);
		EXPECT_EQ(host.describe(), kOfxStatOK);
		EXPECT_EQ(host.contextProblems(), std::vector<std::string>{});
		open();
	}
	EffectRig(const EffectRig&) = delete;
	EffectRig& operator=(const EffectRig&) = delete;
	~EffectRig()
	{
		instance.reset();
		host.unload();
		ofxgrip::PluginRegistry::instance().clear();
	}
	void open(const std::function<void(mini::ParamSet&)>& restore = {}, const char* context = kOfxImageEffectContextFilter)
	{
		std::unique_ptr<mini::Instance> opened = host.createInstance(context, project, {}, restore);
		ASSERT_NE(opened, nullptr);
		instance = std::move(opened);
		instance->setInput("Source", ofxgrip::testing::flat({0.5f, 0.25f, 0, 0.5f}, ofxgrip::Components::RGBA, {0, 0, kWide, kHigh}));
	}
	/*! Saves the instance and opens what the project holds. */
	void reopen()
	{
		instance->prepareToSave();
		open([this](mini::ParamSet& params) { instance->copySavedTo(params); });
	}
	bool flag(const std::string& name, const char* property, int fallback) const { return instance->param(name)->props().getInt(property, fallback) != 0; }

	mini::MiniHost host;
	mini::Project project;
	std::unique_ptr<mini::Instance> instance;
};

/*! The mini host with a `Probe`. */
class Rig : public EffectRig {
public:
	explicit Rig(std::function<void(Probe&)> prepare = {}, mini::HostOptions options = mini::HostOptions::spec())
	: EffectRig(
		  [prepare] {
			  auto effect = std::make_unique<Probe>();
			  if (prepare) {
				  prepare(*effect);
			  }
			  return effect;
		  },
		  std::move(options))
	{
	}
};

/*! A color that names its place, with an alpha of one half. */
inline std::shared_ptr<ofxgrip::ImageBuffer> places(const RectI& bounds = {0, 0, kWide, kHigh})
{
	return paint([](int x, int y) { return Pixel{static_cast<float>(x) / 128, static_cast<float>(y) / 128, 0.125f, 0.5f}; }, ofxgrip::Components::RGBA, bounds);
}

inline void expectPixel(const mini::RenderResult& result, int x, int y, Pixel expected, float tolerance = 1e-5f)
{
	ofxgrip::testing::expectPixel(result, x, y, expected, tolerance);
}

}  // namespace sample
