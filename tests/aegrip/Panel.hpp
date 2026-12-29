// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// An effect of a test's own features, and a panel that shows it.
#pragma once

#include "Sample.hpp"

#include <ofxgrip/adapters/aegrip/EffectFeature.hpp>

#include <gtest/gtest.h>

namespace sample {

struct Plain : Effect {
	std::function<void(EffectDescriptor&)> describe;
	std::function<void(ParamDeclarations&)> declareAll;
	std::function<Error(const RenderFrame&)> work;
	void setup(EffectDescriptor& descriptor) override
	{
		descriptor.name = "Plain";
		descriptor.matchName = "com.example.plain";
		descriptor.category = "Samples";
		if (describe) {
			describe(descriptor);
		}
	}
	void declareParams(ParamDeclarations& params) override
	{
		if (declareAll) {
			declareAll(params);
		}
	}
	Error render(const RenderFrame& frame) const override { return work ? work(frame) : Effect::render(frame); }
};

/*! Makes a `Plain` whenever it is asked. */
inline EffectMaker plainMaker(std::function<void(EffectDescriptor&)> describe, std::function<void(ParamDeclarations&)> declareAll = {}, std::function<Error(const RenderFrame&)> work = {})
{
	return [=] {
		auto effect = std::make_unique<Plain>();
		effect->describe = describe;
		effect->declareAll = declareAll;
		effect->work = work;
		return effect;
	};
}

inline std::shared_ptr<const EffectDeclaration> plain(std::function<void(EffectDescriptor&)> describe, std::function<void(ParamDeclarations&)> declareAll = {})
{
	std::vector<Error> problems;
	auto declaration = EffectDeclaration::make(plainMaker(std::move(describe), std::move(declareAll)), problems);
	for (const Error& error : problems) {
		ADD_FAILURE() << error.describe();
	}
	return declaration;
}

/*! A host that also remembers what is hidden and disabled. */
class PanelHost final : public TableHost {
public:
	using TableHost::TableHost;
	Error setHidden(const ParamSpec& spec, bool hidden) override
	{
		hiddenStates[spec.id] = hidden;
		return Error::none();
	}
	Error setEnabled(const ParamSpec& spec, bool enabled) override
	{
		enabledStates[spec.id] = enabled;
		return Error::none();
	}
	std::map<ParameterId, bool> hiddenStates;
	std::map<ParameterId, bool> enabledStates;
};

inline Error change(const EffectDeclaration& effect, ParamHost& host, ParameterId id, Instance& instance)
{
	ParamChange edit(id, instance, effect.params(), host);
	return effect.paramChanged(edit);
}

inline Error change(const EffectDeclaration& effect, ParamHost& host, ParameterId id)
{
	Instance instance = Instance::create(nullptr);
	return change(effect, host, id, instance);
}

/*! Picks a row of a menu by its key. */
inline Error pick(const EffectDeclaration& effect, TableHost& host, ParameterId menu, const char* key, Instance& instance)
{
	host.values[menu] = {Value(effect.params().find(menu)->entryIndex(key)), nullptr};
	return change(effect, host, menu, instance);
}

inline void refresh(const EffectDeclaration& effect, ParamHost& host, const Instance& instance)
{
	ParamAppearance appearance(effect.params(), host);
	ASSERT_FALSE(effect.updateParamsUI(appearance, instance));
}

inline std::shared_ptr<const RenderSnapshot> snapshotOf(const EffectDeclaration& effect, PreRenderHost& host, const Instance* instance = nullptr)
{
	RenderInfo info;
	info.time = *HostTime::ofFrame(12, info.frameRate);
	info.requested = {0, 0, 200, 100};
	info.layerWidth = 200;
	info.layerHeight = 100;
	const Instance fresh = Instance::create(nullptr);
	const auto made = PreRender::run(effect, (instance != nullptr ? *instance : fresh).view(), info, host);
	EXPECT_TRUE(made.ok()) << made.error().describe();
	return made.ok() ? made.value() : nullptr;
}

inline ParamValue number(double value)
{
	return {Value(value), nullptr};
}

inline ParamValue stateValue(InstanceState state)
{
	return {{}, std::make_shared<const InstanceState>(std::move(state))};
}

inline InstanceState stateIn(TableHost& host)
{
	return *static_cast<const InstanceState*>(host.values.at(kInstanceState.id).arbitrary.get());
}

}  // namespace sample
