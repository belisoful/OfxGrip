// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/features/PhysicsBake.hpp>

#include "StoredFrames.hpp"

#include <ofxgrip/ofx/effect/ImageEffect.hpp>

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
	PersistenceService& state = effect.host().state();
	return store_.locked([&](FrameData& data) {
		if (!data.dirty() && !dirtyOverride_) {
			return Error::none();
		}
		if (Error e = state.store(kPersistenceKey, data.encode())) {
			return e;
		}
		data.clearDirty();
		dirtyOverride_ = false;
		return Error::none();
	});
}

std::vector<long> PhysicsBake::steps() const
{
	std::vector<long> out = store_.locked([](const FrameData& data) { return data.frames(); });
	std::erase(out, FrameDataSimulationStore::kSignatureRecord);
	return out;
}

OFXGRIP_NAMESPACE_END
