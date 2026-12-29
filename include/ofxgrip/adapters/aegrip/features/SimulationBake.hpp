// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SimulationBake.hpp
	@brief The simulated steps of an applied effect, saved with the project.

	Introduced in OfxGrip 0.5.0. A physics engine keeps the steps it simulates in a `SimulationStore` and
	plays them back. The feature gives each applied effect OfxGrip's `PhysicsBake` component:

		void setup(EffectDescriptor& d) override { bakes_ = &d.add<PhysicsBake>(); }
		...
		SimulationStore& steps = bakes_->bake(frame.snapshot().instanceId())->store();
		steps.invalidateIfSignatureChanged(simulation);

	- The steps are read when the project opens. After a render that added steps, the feature asks the host
	  for the sync that saves them.
	- The steps do not follow undo. They follow from the simulation's inputs, and a changed signature clears
	  them.
	- Large steps are files in the plug-in's cache folder.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/EffectFeature.hpp>
#include <ofxgrip/core/SimulationStore.hpp>
#include <ofxgrip/ofx/features/PhysicsBake.hpp>

#include <memory>
#include <string>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! The steps of one applied effect. */
using SimulationBake = ofxgrip::PhysicsBake;

/*! The feature. */
class PhysicsBake final : public EffectFeature {
public:
	PhysicsBake();
	/*! AEGrip's form. The applied effect's own cache folder holds the files here, so `paths` is not used. */
	explicit PhysicsBake(const std::shared_ptr<PathService>& paths);
	~PhysicsBake() override;
	void setup(EffectDescriptor& descriptor) override;

	/*! The steps of an applied effect. An identifier that no applied effect has gets an empty bake that
	    nothing saves. */
	std::shared_ptr<SimulationBake> bake(const std::string& instanceId) const;

private:
	friend class Space;
	class Keeper;
	struct Applied;
	std::unique_ptr<Applied> applied_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
