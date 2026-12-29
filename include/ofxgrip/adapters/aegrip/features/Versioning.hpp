// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Versioning.hpp
	@brief Brings the parameters of an old project forward.

	Introduced in OfxGrip 0.5.0. Each applied effect gets OfxGrip's `Versioning` component, which saves the
	versions with the project. An effect from an older project keeps its old record, or has none and counts as
	schema 0. The component migrates it when the host opens it:

	- A move takes the value and the keyframes of a parameter to the parameter that replaces it. The effect
	  declares both, and hides the old one.
	- The author's function changes values any other way.

	OpenFX takes a new value while an instance is created. The migration therefore runs once, before the
	effect's `sequenceRestored` and before any render. AEGrip migrates each render of an old project until the
	user's first edit, because Adobe takes no value before that.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/EffectFeature.hpp>
#include <ofxgrip/core/Types.hpp>

#include <functional>
#include <map>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

using ofxgrip::Version;

/*! The versions an effect was applied with. */
struct StoredVersion {
	unsigned schema{0};  /*!< The version of the parameter set, which the author raises. */
	Version plugin;
	bool operator==(const StoredVersion&) const = default;
};

/*! The parameters that take another one's place after a schema version. */
struct SchemaMoves {
	unsigned fromSchema{0};
	std::map<ParameterId, ParameterId> moves{};  /*!< Old parameter → new parameter, of one type. */
};

/*! The values a migration works on: the project's parameters at one time. */
class MigrationValues {
public:
	virtual ~MigrationValues() = default;
	virtual const HostProfile& profile() const = 0;
	/*! The value, or what this run wrote. An undeclared ID throws. */
	virtual ParamValue read(ParameterId id) const = 0;
	virtual Error write(ParameterId id, ParamValue value) = 0;
	/*! The layer's size in the pixels that point values count. */
	virtual Point2D layerSize() const = 0;
	/*! The size of those pixels against full resolution. */
	virtual Point2D downsample() const { return {1, 1}; }
};

/*! The feature. */
class Versioning final : public EffectFeature {
public:
	/*! Changes the values of an effect that was applied with `from`. It runs after the moves, also when
	    only the plug-in version is older. It runs once for each keyframe of the parameters it uses, so
	    it depends on its arguments alone. Its writes reach the project after the last run, and an error
	    drops them all. The next opening then migrates again. */
	using Migrate = std::function<Error(const StoredVersion& from, const StoredVersion& to, MigrationValues& values)>;

	explicit Versioning(StoredVersion current, std::vector<SchemaMoves> steps = {}, Migrate migrate = {});

	void setup(EffectDescriptor& descriptor) override;
	const StoredVersion& current() const noexcept { return current_; }

private:
	StoredVersion current_;
	std::vector<SchemaMoves> steps_;
	Migrate migrate_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
