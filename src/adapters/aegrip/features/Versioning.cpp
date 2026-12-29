// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/features/Versioning.hpp>

#include "../EffectAdapter.hpp"

#include <ofxgrip/ofx/features/Versioning.hpp>

#include <optional>
#include <set>
#include <string>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

/*! One run of the author's function, at a frame or at the host's current time. It holds the writes back. */
class ValuesAt final : public MigrationValues {
public:
	ValuesAt(EffectAdapter& effect, std::optional<Time> frame) : effect_(effect), params_(effect.declaration().params(), effect.paramHost()), frame_(frame) {}
	const HostProfile& profile() const override { return params_.profile(); }
	ParamValue read(ParameterId id) const override
	{
		used_.insert(id);
		if (const auto written = writes_.find(id); written != writes_.end()) {
			return written->second;
		}
		const ParamSpec* spec = params_.table().find(id);
		if (!frame_ || spec == nullptr) {
			return params_.read(id);
		}
		ParamValue value;
		if (Error error = effect_.readFrame(*spec, *frame_, value)) {
			throw OfxGripException(std::move(error));
		}
		return value;
	}
	Error write(ParameterId id, ParamValue value) override
	{
		const ParamSpec* spec = params_.table().find(id);
		if (spec == nullptr || !spec->hasValue()) {
			return Error::make(ErrorCode::Failed, "The effect failed.", "a migration writes the undeclared parameter " + std::to_string(id));
		}
		if (spec->type != ParamType::Arbitrary) {
			Result<Value> accepted = spec->accept(value.value);
			if (!accepted.ok()) {
				return accepted.error();
			}
			value.value = std::move(accepted.value());
		} else if (value.arbitrary == nullptr) {
			return Error::make(ErrorCode::Failed, "The effect failed.", "a migration writes no value to the arbitrary parameter " + std::to_string(id));
		}
		used_.insert(id);
		writes_[id] = std::move(value);
		return Error::none();
	}
	Point2D layerSize() const override { return params_.layerSize(); }

	const std::set<ParameterId>& used() const noexcept { return used_; }
	const std::map<ParameterId, ParamValue>& writes() const noexcept { return writes_; }
	std::optional<Time> frame() const noexcept { return frame_; }

private:
	EffectAdapter& effect_;
	ParamReader params_;
	std::optional<Time> frame_;
	mutable std::set<ParameterId> used_;
	std::map<ParameterId, ParamValue> writes_;
};

Error migrateValues(EffectAdapter& effect, const Versioning::Migrate& migrate, const StoredVersion& from, const StoredVersion& to)
{
	const ParamTable& table = effect.declaration().params();
	ValuesAt now(effect, std::nullopt);
	if (Error error = migrate(from, to, now)) {
		return error;
	}
	std::set<Time> frames;
	for (const ParameterId id : now.used()) {
		const std::vector<Time> keys = effect.keyframes(*table.find(id));
		frames.insert(keys.begin(), keys.end());
	}
	std::vector<ValuesAt> runs;
	runs.reserve(frames.size());
	for (const Time frame : frames) {
		if (Error error = migrate(from, to, runs.emplace_back(effect, frame))) {
			return error;
		}
	}
	for (const auto& [id, value] : now.writes()) {
		if (frames.empty() || !table.find(id)->animates) {
			if (Error error = effect.paramHost().write(*table.find(id), value)) {
				return error;
			}
		}
	}
	for (const ValuesAt& run : runs) {
		for (const auto& [id, value] : run.writes()) {
			if (table.find(id)->animates) {
				if (Error error = effect.writeKeyframe(*table.find(id), *run.frame(), value)) {
					return error;
				}
			}
		}
	}
	return Error::none();
}

std::vector<ofxgrip::SchemaRenames> renamesOf(const std::vector<SchemaMoves>& steps)
{
	std::vector<ofxgrip::SchemaRenames> out;
	for (const SchemaMoves& step : steps) {
		ofxgrip::SchemaRenames renames{step.fromSchema, {}};
		for (const auto& [from, to] : step.moves) {
			renames.renames[ParameterMap::nameOf(from)] = ParameterMap::nameOf(to);
		}
		out.push_back(std::move(renames));
	}
	return out;
}

/*! OfxGrip's component with the author's function as its hook. */
class Migration final : public ofxgrip::Versioning {
public:
	Migration(const StoredVersion& current, const std::vector<SchemaMoves>& steps, aegrip::Versioning::Migrate migrate)
	: ofxgrip::Versioning({current.schema, current.plugin}, renamesOf(steps), [this](unsigned from, unsigned, Version plugin) { return run({from, plugin}); }), current_(current), migrate_(std::move(migrate))
	{
	}
	Error created(ImageEffect& effect) override
	{
		effect_ = static_cast<EffectAdapter*>(&effect);
		return ofxgrip::Versioning::created(effect);
	}

private:
	Error run(const StoredVersion& from)
	{
		if (!migrate_) {
			return Error::none();
		}
		try {
			return migrateValues(*effect_, migrate_, from, current_);
		} catch (const OfxGripException& failure) {
			return failure.error();
		}
	}

	StoredVersion current_;
	aegrip::Versioning::Migrate migrate_;
	EffectAdapter* effect_{nullptr};
};

}  // namespace

Versioning::Versioning(StoredVersion current, std::vector<SchemaMoves> steps, Migrate migrate) : current_(current), steps_(std::move(steps)), migrate_(std::move(migrate)) {}

void Versioning::setup(EffectDescriptor& descriptor)
{
	descriptor.component<Migration>(current_, steps_, migrate_);
}

OFXGRIP_AEGRIP_NAMESPACE_END
