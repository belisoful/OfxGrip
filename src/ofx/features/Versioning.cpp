// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/features/Versioning.hpp>

#include "../effect/InstanceActions.hpp"

#include <algorithm>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr std::string_view kMagic = "OGVR";
constexpr std::uint16_t kCodecVersion = 1;

}  // namespace

Versioning::Versioning(StoredVersion current, std::vector<SchemaRenames> steps, MigrateHook hook) : current_(current), steps_(std::move(steps)), hook_(std::move(hook))
{
	std::stable_sort(steps_.begin(), steps_.end(), [](const SchemaRenames& a, const SchemaRenames& b) { return a.fromSchemaVersion < b.fromSchemaVersion; });
}

Bytes Versioning::encode(const StoredVersion& version)
{
	Bytes out;
	ByteWriter w(out);
	w.raw(kMagic);
	w.u16(kCodecVersion);
	w.u32(version.schemaVersion);
	w.u32(version.pluginVersion.major);
	w.u32(version.pluginVersion.minor);
	w.u32(version.pluginVersion.patch);
	return out;
}

Error Versioning::decode(const Bytes& bytes, StoredVersion& out)
{
	ByteReader r(bytes);
	std::uint16_t codec = 0;
	StoredVersion v;
	if (!r.magic(kMagic) || !r.u16(codec) || !r.u32(v.schemaVersion) || !r.u32(v.pluginVersion.major) || !r.u32(v.pluginVersion.minor) || !r.u32(v.pluginVersion.patch)) {
		return Error::make(ErrorCode::Codec, "The stored version record is unreadable");
	}
	if (codec > kCodecVersion) {
		return Error::make(ErrorCode::Codec, "The stored version record is from a newer OfxGrip");
	}
	out = v;
	return Error::none();
}

Error Versioning::created(ImageEffect& effect)
{
	PersistenceService& state = effect.host().state();
	LogService& log = effect.host().log();
	Bytes bytes;
	if (state.load(kPersistenceKey, bytes).ok()) {
		StoredVersion stored;
		if (Error e = decode(bytes, stored)) {
			log.warning("The stored version is unreadable; treating the instance as schema 0: " + e.describe());
			stored = StoredVersion{};
		}
		stored_ = stored;
	} else if (effect.host().restored()) {
		// The saved state has no version record: a document saved before versioning existed.
		stored_ = StoredVersion{};
	}
	if (stored_ == current_) {
		return Error::none();
	}
	if (stored_ && stored_->schemaVersion > current_.schemaVersion) {
		log.warning("The document was saved by a newer schema (" + std::to_string(stored_->schemaVersion) + " > " + std::to_string(current_.schemaVersion) + ")");
		return Error::none();
	}
	if (stored_) {
		migrationError_ = migrate(effect, *stored_);
		if (migrationError_) {
			log.error("Migration failed; the stored version stays at schema " + std::to_string(stored_->schemaVersion) + ": " + migrationError_.describe());
			return Error::none();
		}
		migrated_ = true;
	}
	state.store(kPersistenceKey, encode(current_));
	return Error::none();
}

Error Versioning::migrate(ImageEffect& effect, const StoredVersion& from)
{
	ParamAccess& params = InstanceActions::paramAccess(effect);
	for (const SchemaRenames& step : steps_) {
		if (step.fromSchemaVersion < from.schemaVersion || step.fromSchemaVersion >= current_.schemaVersion) {
			continue;
		}
		for (const auto& [oldName, newName] : step.renames) {
			if (!params.has(oldName) || !params.has(newName)) {
				effect.host().log().warning("Rename " + oldName + " → " + newName + " skipped: a side is not declared on this host");
				continue;
			}
			if (Error e = params.copy(newName, oldName)) {
				return e.with("migration", oldName + " → " + newName);
			}
		}
		for (const auto& [name, value] : step.values) {
			if (!params.has(name)) {
				effect.host().log().warning("The value of " + name + " for older projects is skipped: it is not declared on this host");
				continue;
			}
			if (Error e = params.write(name, value)) {
				return e.with("migration", name);
			}
		}
	}
	return hook_ ? hook_(from.schemaVersion, current_.schemaVersion, from.pluginVersion) : Error::none();
}

OFXGRIP_NAMESPACE_END
