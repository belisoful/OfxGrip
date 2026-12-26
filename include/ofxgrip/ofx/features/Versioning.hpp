// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Versioning.hpp
	@brief The feature that records the versions an instance was saved with, and migrates an
	       instance an older version saved.

	Introduced in OfxGrip 0.5.0. The record is a blob of the instance state. On creation the feature
	compares its schema version with the current one. An older record runs the renames in order, then
	the migration hook. The new record is stored after both succeed, so a failed migration runs again
	on the next open. A new instance records the current version at once.
*/
#pragma once

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/ofx/components/Component.hpp>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The versions an instance is saved with. */
struct StoredVersion {
	unsigned schemaVersion{0};  /*!< The version of the parameter set, which the author raises. */
	Version pluginVersion;
	bool operator==(const StoredVersion&) const = default;
};

/*! The parameters that change their name after a schema version. */
struct SchemaRenames {
	unsigned fromSchemaVersion{0};
	std::map<std::string, std::string> renames;  /*!< Old name → new name. The effect declares both. */
	bool operator==(const SchemaRenames&) const = default;
};

class Versioning : public Component {
public:
	/*! The key of the record in the instance state. */
	static constexpr std::string_view kPersistenceKey = "ofxgrip.version";
	/*! Before the features that load what they keep, so a renamed parameter has its value when they
	    read it. */
	static constexpr int kPriority = -19;
	/*! `(fromSchema, toSchema, fromPluginVersion)`. Runs after the renames, also when only the
	    plug-in version is older. An error leaves the stored record unchanged. */
	using MigrateHook = std::function<Error(unsigned fromSchema, unsigned toSchema, Version fromVersion)>;

	explicit Versioning(StoredVersion current, std::vector<SchemaRenames> steps = {}, MigrateHook hook = {});

	int priority() const noexcept override { return kPriority; }
	Error created(ImageEffect& effect) override;

	/*! The record found on creation, or none in a new instance. An instance with other state and no
	    record, or with an unreadable one, counts as schema 0. */
	const std::optional<StoredVersion>& stored() const noexcept { return stored_; }
	/*! Whether a migration ran on creation. */
	bool migrated() const noexcept { return migrated_; }
	/*! The error of a failed migration. */
	const Error& migrationError() const noexcept { return migrationError_; }

	static Bytes encode(const StoredVersion& version);
	static Error decode(const Bytes& bytes, StoredVersion& out);

protected:
	/*! Whether the instance has a parameter of this name. */
	virtual bool hasParameter(ImageEffect& effect, const std::string& name) const;
	/*! Gives a renamed parameter the value and the keyframes of the old one. */
	virtual Error rename(ImageEffect& effect, const std::string& from, const std::string& to);

private:
	Error migrate(ImageEffect& effect, const StoredVersion& from);

	StoredVersion current_;
	std::vector<SchemaRenames> steps_;
	MigrateHook hook_;
	std::optional<StoredVersion> stored_;
	bool migrated_{false};
	Error migrationError_;
};

OFXGRIP_NAMESPACE_END
