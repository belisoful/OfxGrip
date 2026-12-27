// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/Effect.hpp>

#include <ofxgrip/adapters/aegrip/FrameKernel.hpp>

#include <exception>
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
		declaration->effect_ = maker();
		declaration->effect_->setup(declaration->descriptor_);
		declaration->effect_->declareParams(params);
		declaration->kernels_ = std::move(collector.kernels);
	} catch (const OfxGripException& failure) {
		problems.push_back(failure.error());
		return nullptr;
	} catch (const std::exception& failure) {
		problems.push_back(Error::make(ErrorCode::Failed, "The effect failed.", failure.what()));
		return nullptr;
	}
	params.framework_ = true;
	if (declaration->descriptor_.state) {
		params.arbitrary<InstanceState>(kInstanceState.id, "State").defaultValue(*declaration->descriptor_.state).valueInOldProjects(InstanceState{}).notAnimated().hidden();
	}
	problems = checkDescriptor(declaration->descriptor_);
	declaration->params_ = ParamTable::build(std::move(params), problems);
	return problems.empty() ? declaration : nullptr;
}

Error EffectDeclaration::preRender(PreRender& pre) const
{
	if (Error failed = effect_->preRender(pre)) {
		return failed;
	}
	pre.requireResult();
	return Error::none();
}

OFXGRIP_AEGRIP_NAMESPACE_END
