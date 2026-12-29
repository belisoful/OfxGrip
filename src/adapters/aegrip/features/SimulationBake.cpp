// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/features/SimulationBake.hpp>

#include "AppliedBakes.hpp"

#include "../EffectAdapter.hpp"

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! OfxGrip's component for one applied effect. A duplicate can share its steps. */
class PhysicsBake::Keeper final : public Component {
public:
	explicit Keeper(Applied& applied) : applied_(applied) {}
	int priority() const noexcept override { return SimulationBake::kPriority; }
	Error created(ImageEffect& effect) override
	{
		applied_.add(static_cast<EffectAdapter&>(effect).ids(), bake_);
		return bake_->created(effect);
	}
	void destroyed(ImageEffect&) noexcept override { applied_.remove(bake_); }
	Error flush(ImageEffect& effect) override { return bake_->flush(effect); }
	Error syncPrivateData(ImageEffect& effect) override { return bake_->syncPrivateData(effect); }
	Error rendered(ImageEffect& effect, ofxgrip::RenderFrame& frame) override { return bake_->rendered(effect, frame); }

private:
	Applied& applied_;
	const std::shared_ptr<SimulationBake> bake_{std::make_shared<SimulationBake>()};
};

PhysicsBake::PhysicsBake() : applied_(std::make_unique<Applied>()) {}

PhysicsBake::PhysicsBake(const std::shared_ptr<PathService>&) : PhysicsBake() {}

PhysicsBake::~PhysicsBake() = default;

void PhysicsBake::setup(EffectDescriptor& descriptor)
{
	descriptor.components.push_back([this](ContextDescriptor& context) { static_cast<void>(context.add<Keeper>(*applied_)); });
}

std::shared_ptr<SimulationBake> PhysicsBake::bake(const std::string& instanceId) const
{
	std::shared_ptr<SimulationBake> found = applied_->find(instanceId);
	return found != nullptr ? found : std::make_shared<SimulationBake>();
}

OFXGRIP_AEGRIP_NAMESPACE_END
