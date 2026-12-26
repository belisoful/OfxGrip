// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  PhysicsBake.hpp
	@brief The feature that keeps an instance's physics bake.

	Introduced in OfxGrip 0.5.0. The bake is a `FrameData` of simulated steps, keyed by step index,
	behind a `FrameDataSimulationStore` that a physics engine memoizes into. Render threads may write
	to the store while the instance saves it.

	- The bake is saved with the instance under `ofxgrip.physicsBake`. It is read when the instance is
	  created, and written before the host saves or copies the instance and at a flush, when it changed.
	- Large steps spill to the plug-in's cache folder under `physics`.
	- A changed simulation signature clears the steps (`SimulationStore::invalidateIfSignatureChanged`).
*/
#pragma once

#include <ofxgrip/ofx/components/Priority.hpp>
#include <ofxgrip/core/FrameData.hpp>
#include <ofxgrip/core/SimulationStore.hpp>
#include <ofxgrip/ofx/components/Component.hpp>

#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

class PhysicsBake : public Component {
public:
	/*! The state key the encoded bake is saved under. */
	static constexpr std::string_view kPersistenceKey = "ofxgrip.physicsBake";
	static constexpr int kPriority = kPriorityFrameworkCapture;

	PhysicsBake() : store_(data_) {}

	int priority() const noexcept override { return kPriority; }
	Error created(ImageEffect& effect) override;
	Error flush(ImageEffect& effect) override;
	Error syncPrivateData(ImageEffect& effect) override { return flush(effect); }

	/*! The store a physics engine memoizes steps into. */
	SimulationStore& store() noexcept { return store_; }
	/*! Whether the instance opened with a saved bake. */
	bool loadedFromDocument() const noexcept { return loadedFromDocument_; }
	/*! The steps the bake holds, without the signature. */
	std::vector<long> steps() const;

private:
	FrameData data_;
	FrameDataSimulationStore store_;
	bool loadedFromDocument_{false};
	bool dirtyOverride_{false};
};

OFXGRIP_NAMESPACE_END
