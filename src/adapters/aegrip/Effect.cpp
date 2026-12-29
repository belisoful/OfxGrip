// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/Effect.hpp>

#include <ofxgrip/adapters/aegrip/EffectFeature.hpp>
#include <ofxgrip/adapters/aegrip/FrameKernel.hpp>
#include <ofxgrip/ofx/effect/RenderWatermark.hpp>

#include <algorithm>
#include <exception>
#include <optional>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

Error Effect::preRender(PreRender& pre) const
{
	pre.request(kInput, pre.requested());
	pre.resultFrom(kInput);
	return Error::none();
}

Error Effect::render(const RenderFrame& frame) const
{
	return frame.copy(kInput);
}

std::shared_ptr<const EffectDeclaration> EffectDeclaration::make(const EffectMaker& maker, std::vector<Error>& problems)
{
	std::shared_ptr<EffectDeclaration> declaration(new EffectDeclaration);
	ParamDeclarations params;
	try {
		FrameKernel::Collector collector;
		declaration->declare(maker, params);
		declaration->kernels_ = std::move(collector.kernels);
	} catch (const OfxGripException& failure) {
		problems.push_back(failure.error());
		return nullptr;
	} catch (const std::exception& failure) {
		problems.push_back(Error::make(ErrorCode::Failed, "The effect failed.", failure.what()));
		return nullptr;
	}
	problems = checkDescriptor(declaration->descriptor_);
	declaration->params_ = ParamTable::build(std::move(params), problems);
	return problems.empty() ? declaration : nullptr;
}

void EffectDeclaration::declare(const EffectMaker& maker, ParamDeclarations& params)
{
	effect_ = maker();
	effect_->setup(descriptor_);
	std::vector<std::shared_ptr<EffectFeature>>& features = descriptor_.features;
	std::stable_sort(features.begin(), features.end(), [](const auto& a, const auto& b) { return a->priority() < b->priority(); });
	// A feature adds no other one, so the list stands still.
	const std::vector<std::shared_ptr<EffectFeature>> fixed = features;
	for (const std::shared_ptr<EffectFeature>& feature : fixed) {
		feature->setup(descriptor_);
	}
	features = fixed;

	effect_->declareParams(params);
	params.framework_ = true;
	for (const std::shared_ptr<EffectFeature>& feature : features) {
		feature->declareParams(params);
	}
	if (descriptor_.state) {
		params.arbitrary<InstanceState>(kInstanceState.id, "State").defaultValue(*descriptor_.state).valueInOldProjects(InstanceState{}).notAnimated().hidden();
	}
	for (const std::shared_ptr<EffectFeature>& feature : features) {
		feature->paramsDeclared(params);
	}
}

template <typename Hook>
Error EffectDeclaration::eachFeature(const Hook& hook) const
{
	for (const std::shared_ptr<EffectFeature>& feature : descriptor_.features) {
		if (Error error = hook(std::as_const(*feature))) {
			return error;
		}
	}
	return Error::none();
}

Error EffectDeclaration::sequenceCreated(Instance& instance) const
{
	const Error failed = eachFeature([&](const EffectFeature& feature) { return feature.sequenceCreated(instance); });
	return failed ? failed : effect_->sequenceCreated(instance);
}

Error EffectDeclaration::sequenceRestored(Instance& instance) const
{
	const Error failed = eachFeature([&](const EffectFeature& feature) { return feature.sequenceRestored(instance); });
	return failed ? failed : effect_->sequenceRestored(instance);
}

void EffectDeclaration::sequenceDestroyed(const Instance& instance) const
{
	effect_->sequenceDestroyed(instance);
	for (auto feature = descriptor_.features.rbegin(); feature != descriptor_.features.rend(); ++feature) {
		std::as_const(**feature).sequenceDestroyed(instance);
	}
}

void EffectDeclaration::sequenceRenamed(const std::string& from, const Instance& instance) const
{
	for (const std::shared_ptr<EffectFeature>& feature : descriptor_.features) {
		std::as_const(*feature).sequenceRenamed(from, instance);
	}
	effect_->sequenceRenamed(from, instance);
}

Error EffectDeclaration::paramChanged(ParamChange& change) const
{
	const Error failed = eachFeature([&](const EffectFeature& feature) { return feature.paramChanged(change); });
	return failed ? failed : effect_->paramChanged(change);
}

Error EffectDeclaration::controlWrites(ParameterId id, ParamWriter& params) const
{
	return eachFeature([&](const EffectFeature& feature) { return feature.controlWrites(id, params); });
}

Error EffectDeclaration::updateParamsUI(ParamAppearance& params, const Instance& instance) const
{
	// A look the host cannot show must not keep the features from setting theirs, so none stops the others.
	Error first = effect_->updateParamsUI(params, instance);
	static_cast<void>(eachFeature([&](const EffectFeature& feature) {
		const Error failed = feature.updateParamsUI(params, instance);
		first = first ? first : failed;
		return Error::none();
	}));
	return first;
}

Error EffectDeclaration::preRender(PreRender& pre) const
{
	Error failed = eachFeature([&](const EffectFeature& feature) { return feature.prepare(pre); });
	failed = failed ? failed : effect_->preRender(pre);
	if (failed) {
		return failed;
	}
	pre.requireResult();
	return eachFeature([&](const EffectFeature& feature) { return feature.preRender(pre); });
}

Error EffectDeclaration::render(const RenderFrame& frame) const
{
	const Error failed = effect_->render(frame);
	return failed ? failed : eachFeature([&](const EffectFeature& feature) {
		const std::optional<WatermarkConfiguration> mark = feature.watermark(frame.snapshot());
		return mark ? applyRenderWatermark(frame.native(), *mark) : Error::none();
	});
}

void EffectDeclaration::tearDown() const
{
	for (auto feature = descriptor_.features.rbegin(); feature != descriptor_.features.rend(); ++feature) {
		(*feature)->teardown();
	}
	effect_->teardown();
}

OFXGRIP_AEGRIP_NAMESPACE_END
