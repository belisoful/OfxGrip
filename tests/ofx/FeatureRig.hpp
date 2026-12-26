// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Runs one feature in the mini host: on a native effect a test describes with a function, and on an
// effect made from a manifest.
#pragma once

#include <ofxgrip/minihost/MiniHost.hpp>
#include <ofxgrip/ofx/Effect.hpp>
#include <ofxgrip/ofx/effect/InstanceStateCodec.hpp>
#include <ofxgrip/ofx/effect/Registration.hpp>

#include "ofxParam.h"

#include <gtest/gtest.h>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ofxgrip::testing {

/*! A host with one plug-in, and one instance of it. */
class FeatureRig {
public:
	using Restore = std::function<void(minihost::ParamSet&)>;

	FeatureRig(const FeatureRig&) = delete;
	FeatureRig& operator=(const FeatureRig&) = delete;
	virtual ~FeatureRig()
	{
		instance.reset();
		host.unload();
		PluginRegistry::instance().clear();
	}

	/*! Replaces the instance with a new one, whose parameters `restore` sets as a project does. */
	void open(const Restore& restore = {})
	{
		instance.reset();
		instance = make(restore);
		ASSERT_NE(instance, nullptr);
	}
	std::unique_ptr<minihost::Instance> make(const Restore& restore = {}) { return host.createInstance(kOfxImageEffectContextFilter, project, {}, restore); }
	/*! Sets a parameter as the user does. */
	OfxStatus edit(const std::string& name, double value)
	{
		instance->setParam(name, {value});
		return instance->instanceChanged(name);
	}
	bool secret(const std::string& name) const { return instance->param(name)->props().getInt(kOfxParamPropSecret, 0) != 0; }
	bool enabled(const std::string& name) const { return instance->param(name)->props().getInt(kOfxParamPropEnabled, 1) != 0; }
	/*! Opens an instance as a project that holds the state blobs does. */
	void openWith(const std::map<std::string, Bytes>& blobs)
	{
		open([&blobs](minihost::ParamSet& set) { set.find(kInstanceStateParameterKey)->setStringValue(encodeInstanceState(blobs)); });
	}
	/*! The state blobs a saved project holds now. */
	std::map<std::string, Bytes> saved() const
	{
		std::map<std::string, Bytes> blobs;
		EXPECT_TRUE(decodeInstanceState(minihost::stringValue(*instance, kInstanceStateParameterKey), blobs));
		return blobs;
	}
	double value(const std::string& name) const { return minihost::numericValue(*instance, name).at(0); }

	minihost::MiniHost host;
	minihost::Project project;
	std::unique_ptr<minihost::Instance> instance;

protected:
	explicit FeatureRig(minihost::HostOptions options) : host(std::move(options)) { PluginRegistry::instance().clear(); }
	void start(int index)
	{
		ASSERT_GE(index, 0);
		ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/feature.ofx.bundle"), kOfxStatOK);
		ASSERT_EQ(host.describe(), kOfxStatOK);
		open();
	}
};

/*! A native effect. `describe` runs for each description and again for each instance, so a pointer
    it takes to a component is the one of the last instance. */
class NativeRig final : public FeatureRig {
public:
	using Describe = std::function<void(ContextDescriptor&)>;

	explicit NativeRig(Describe describe, minihost::HostOptions options = minihost::HostOptions::spec()) : FeatureRig(std::move(options))
	{
		describing() = std::move(describe);
		EffectRegistration registration;
		registration.identifier = "com.belisoful.ofxgrip.test.feature.native";
		start(registerEffect<Described>(std::move(registration)));
	}
	ImageEffect& effect() const { return *static_cast<ImageEffect*>(instance->props().getPointer(kOfxPropInstanceData)); }

private:
	class Described final : public ImageEffect {
	public:
		void describe(EffectDescriptor& effect) override { effect.label = "Feature"; }
		void describeInContext(ContextDescriptor& context) override { describing()(context); }
		Error render(RenderFrame&) override { return Error::none(); }
	};
	static Describe& describing()
	{
		static Describe current;
		return current;
	}
};

/*! Calls a function for each event it is given. */
class EventProbe final : public Extension {
public:
	EventProbe(std::string name, EventId id, int priority, std::function<void(Event&)> handler) : name_(std::move(name)), id_(id), priority_(priority), handler_(std::move(handler)) {}
	std::string name() const override { return name_; }
	std::vector<EventId> interests() const override { return {id_}; }
	int priority(EventId) const override { return priority_; }
	void handle(Event& event) override { handler_(event); }

private:
	std::string name_;
	EventId id_;
	int priority_;
	std::function<void(Event&)> handler_;
};

/*! An effect made from a manifest. `extend` loads the author's extensions of each instance. */
class ManifestRig final : public FeatureRig {
public:
	using Extend = std::function<void(ExtensionSystem&)>;

	explicit ManifestRig(EffectManifest manifest, Extend extend = {}, minihost::HostOptions options = minihost::HostOptions::spec()) : FeatureRig(std::move(options))
	{
		extending() = std::move(extend);
		if (manifest.identity.ofxId.empty()) {
			manifest.identity.ofxId = "com.belisoful.ofxgrip.test.feature.manifest";
		}
		if (manifest.identity.name.empty()) {
			manifest.identity.name = "Feature";
		}
		start(PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<Extended>>(std::move(manifest))));
	}
	Effect& effect() const { return of(*instance); }
	static Effect& of(minihost::Instance& instance) { return *static_cast<Effect*>(instance.props().getPointer(kOfxPropInstanceData)); }

private:
	class Extended final : public Effect {
	public:
		void loadExtensions(ExtensionSystem& system) override
		{
			if (extending()) {
				extending()(system);
			}
		}
		Error render(RenderContext&) override { return Error::none(); }
	};
	static Extend& extending()
	{
		static Extend current;
		return current;
	}
};

}  // namespace ofxgrip::testing
