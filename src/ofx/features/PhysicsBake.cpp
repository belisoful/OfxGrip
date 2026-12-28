// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/features/PhysicsBake.hpp>

#include "StoredFrames.hpp"

#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <optional>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

Error PhysicsBake::created(ImageEffect& effect)
{
	const LoadedFrames loaded = loadStoredFrames(effect.host(), kPersistenceKey, "physics", "physics bake", data_);
	loadedFromDocument_ = loaded.found;
	dirtyOverride_ = loaded.fresh;
	return Error::none();
}

Error PhysicsBake::flush(ImageEffect& effect)
{
	const std::optional<Bytes> bake = store_.locked([&](FrameData& data) -> std::optional<Bytes> {
		syncRequested_ = false;
		if (!data.dirty() && !dirtyOverride_) {
			return std::nullopt;
		}
		data.clearDirty();
		dirtyOverride_ = false;
		return data.encode();
	});
	if (!bake) {
		return Error::none();
	}
	// Q-RESOLVE-059: the store asks the host for a sync, which can flush again on this thread before the
	// store returns. The lock is free across it, and the bake counts as saved.
	const Error e = effect.host().state().store(kPersistenceKey, *bake);
	if (e) {
		store_.locked([&](FrameData&) { dirtyOverride_ = true; });
	}
	return e;
}

Error PhysicsBake::rendered(ImageEffect& effect, RenderFrame&)
{
	const bool request = store_.locked([&](const FrameData& data) { return data.dirty() && !std::exchange(syncRequested_, true); });
	if (request) {
		effect.host().requestSync();
	}
	return Error::none();
}

std::vector<long> PhysicsBake::steps() const
{
	std::vector<long> out = store_.locked([](const FrameData& data) { return data.frames(); });
	std::erase(out, FrameDataSimulationStore::kSignatureRecord);
	return out;
}

OFXGRIP_NAMESPACE_END
