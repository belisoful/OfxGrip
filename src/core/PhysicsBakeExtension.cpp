// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/PhysicsBakeExtension.hpp>

#include <ofxgrip/core/Preset.hpp>

OFXGRIP_NAMESPACE_BEGIN

int PhysicsBakeExtension::priority(EventId id) const
{
	switch (id) {
	case EventId::CreateInstance:
		return kPriorityFrameworkCapture;
	case EventId::SyncPrivateData:
	case EventId::Flush:
		return kPriorityFrameworkFlush;
	default:
		return defaultPriority();
	}
}

void PhysicsBakeExtension::handle(Event& event)
{
	switch (event.id) {
	case EventId::CreateInstance:
		loadStored();
		break;
	case EventId::SyncPrivateData:
	case EventId::Flush:
		save();
		break;
	default:
		break;
	}
}

std::vector<long> PhysicsBakeExtension::steps() const
{
	std::vector<long> out = store_.locked([](const FrameData& data) { return data.frames(); });
	std::erase(out, FrameDataSimulationStore::kSignatureRecord);
	return out;
}

void PhysicsBakeExtension::loadStored()
{
	HostServices& services = host()->services();
	const std::filesystem::path spill = services.paths().cacheDirectory() / "physics";
	Bytes stored;
	if (services.persistence().load(kPersistenceKey, stored).ok()) {
		FrameData loaded;
		if (Error e = FrameData::decode(stored, spill, loaded)) {
			services.log().warning("The stored physics bake is unreadable and was discarded: " + e.describe());
		} else {
			data_ = std::move(loaded);
			loadedFromDocument_ = true;
		}
	}
	data_.setSpillDirectory(spill);
	if (data_.instanceUuid.empty()) {
		data_.instanceUuid = Preset::makeUuid();
		dirtyOverride_ = true;
	}
}

void PhysicsBakeExtension::save()
{
	PersistenceService& persistence = host()->services().persistence();
	store_.locked([&](FrameData& data) {
		if (!data.dirty() && !dirtyOverride_) {
			return;
		}
		if (persistence.store(kPersistenceKey, data.encode()).ok()) {
			data.clearDirty();
			dirtyOverride_ = false;
		}
	});
}

OFXGRIP_NAMESPACE_END
