// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/features/Visibility.hpp>

#include "../effect/InstanceActions.hpp"

#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! Answers the names in a rule with the values at the current time. */
class CurrentValues final : public RuleContext {
public:
	explicit CurrentValues(const ParamAccess& params) : params_(params) {}
	std::optional<Value> value(std::string_view key) const override
	{
		Value value;
		return params_.has(key) && params_.read(key, std::nullopt, value).ok() ? std::optional<Value>(std::move(value)) : std::nullopt;
	}
	std::optional<int> optionIndex(std::string_view key, std::string_view option) const override { return params_.optionIndex(key, option); }

private:
	const ParamAccess& params_;
};

}  // namespace

Visibility::Visibility(const std::vector<VisibilityRule>& rules)
{
	for (const VisibilityRule& rule : rules) {
		Entry entry;
		const auto parse = [&](const char* name, const std::string& text, Rule& out) {
			if (Error e = Rule::parse(text, out)) {
				parseFailures_[rule.param] = e.describe();
				warnings_.push_back(std::string(name) + " on " + rule.param + " ignored: " + e.describe());
			}
		};
		parse("visibleWhen", rule.visibleWhen, entry.visible);
		parse("enabledWhen", rule.enabledWhen, entry.enabled);
		if (entry.visible.empty() && entry.enabled.empty()) {
			continue;
		}
		for (const Rule* parsed : {&entry.visible, &entry.enabled}) {
			for (const std::string& name : parsed->references()) {
				dependents_[name].insert(rule.param);
			}
		}
		ruled_.push_back(rule.param);
		entries_[rule.param] = std::move(entry);
	}
}

Error Visibility::created(ImageEffect& effect)
{
	effect_ = &effect;
	for (const std::string& warning : warnings_) {
		effect.host().log().warning(warning);
	}
	if (Error e = applyAll()) {
		effect.host().log().warning("A visibility rule was not applied: " + e.describe());
	}
	return Error::none();
}

void Visibility::destroyed(ImageEffect&) noexcept
{
	effect_ = nullptr;
}

Error Visibility::changed(ImageEffect&, const InstanceChangedArgs& change)
{
	if (!change.isClip) {
		applyDependents(change.name);
	}
	return Error::none();
}

Error Visibility::syncPrivateData(ImageEffect&)
{
	applyAll();
	return Error::none();
}

Error Visibility::applyAll()
{
	Error first;
	for (const std::string& name : ruled_) {
		if (Error e = apply(name, entries_[name]); e && first.ok()) {
			first = std::move(e);
		}
	}
	return first;
}

Error Visibility::applyDependents(std::string_view name)
{
	const auto dependents = dependents_.find(name);
	if (dependents == dependents_.end()) {
		return Error::none();
	}
	Error first;
	for (const std::string& ruled : ruled_) {
		if (dependents->second.count(ruled) == 0) {
			continue;
		}
		if (Error e = apply(ruled, entries_[ruled]); e && first.ok()) {
			first = std::move(e);
		}
	}
	return first;
}

Error Visibility::apply(const std::string& name, const Entry& entry)
{
	if (effect_ == nullptr) {
		return Error::make(ErrorCode::WrongPhase, "The visibility rules have no instance");
	}
	ParamAccess& params = InstanceActions::paramAccess(*effect_);
	const CurrentValues values(params);
	ParamAccess::Control control;
	if (Error e = params.control(name, control)) {
		return e;
	}
	ParamAccess::Control updated = control;
	bool enabled = true;
	if (!entry.enabled.empty()) {
		if (Error e = entry.enabled.evaluate(values, enabled)) {
			return e;
		}
	}
	const bool secretIsPermanent = effect_->host().profile().has(Quirk::SecretIsPermanent);
	if (!entry.visible.empty()) {
		bool visible = true;
		if (Error e = entry.visible.evaluate(values, visible)) {
			return e;
		}
		if (secretIsPermanent) {
			// Q-NUKE-010: the secret flag cannot change after describe; disable instead.
			enabled = enabled && visible;
		} else {
			updated.secret = !visible;
		}
	}
	if (!entry.enabled.empty() || secretIsPermanent) {
		updated.enabled = enabled;
	}
	return updated == control ? Error::none() : params.setControl(name, updated);
}

OFXGRIP_NAMESPACE_END
