// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  PhysicsBakeExtension.hpp
	@brief The framework extension that owns an instance's physics bake.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripPhysicsBake`. The effect base loads it when
	the manifest sets the `physicsBake` property. The bake is a `FrameData` of simulated steps,
	keyed by step index, behind a `FrameDataSimulationStore` that a physics engine memoizes into.

	- The bake loads from the persistence service under `ofxgrip.physicsBake` when the instance is
	  created. It saves there when the host syncs private data and at flush, when it changed.
	  FxGrip reads its bake once and never writes it back.
	- Large steps spill to the plug-in's cache folder under `physics`.
	- A changed simulation signature clears the steps (`SimulationStore::invalidateIfSignatureChanged`).
*/
#pragma once

#include <ofxgrip/core/Extension.hpp>
#include <ofxgrip/core/FrameData.hpp>
#include <ofxgrip/core/SimulationStore.hpp>

#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The extension. Introduced in OfxGrip 0.5.0. */
class PhysicsBakeExtension final : public Extension {
public:
	/*! The persistence key the encoded bake is stored under. */
	static constexpr std::string_view kPersistenceKey = "ofxgrip.physicsBake";

	PhysicsBakeExtension() : store_(data_) {}
	std::string name() const override { return "PhysicsBake"; }
	std::vector<EventId> interests() const override { return {EventId::CreateInstance, EventId::SyncPrivateData, EventId::Flush}; }
	int priority(EventId id) const override;
	void handle(Event& event) override;

	/*! The store a physics engine memoizes steps into. */
	SimulationStore& store() noexcept { return store_; }
	/*! Whether a stored bake was found on creation. */
	bool loadedFromDocument() const noexcept { return loadedFromDocument_; }
	/*! The steps the bake holds, without the signature. */
	std::vector<long> steps() const;

private:
	void loadStored();
	void save();

	FrameData data_;
	FrameDataSimulationStore store_;
	bool loadedFromDocument_{false};
	bool dirtyOverride_{false};
};

OFXGRIP_NAMESPACE_END
