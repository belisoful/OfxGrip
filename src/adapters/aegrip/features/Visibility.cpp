// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/features/Visibility.hpp>

#include <ofxgrip/adapters/aegrip/SystemServices.hpp>

#include <algorithm>
#include <optional>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

/*! Answers the keys in a rule with the current values. */
class CurrentValues final : public RuleContext {
public:
	explicit CurrentValues(const ParamReader& params) : params_(params) {}
	std::optional<Value> value(std::string_view key) const override
	{
		const ParamSpec* spec = params_.table().findKey(key);
		if (spec == nullptr || !spec->hasValue() || spec->type == ParamType::Arbitrary) {
			return std::nullopt;
		}
		const Value value = params_.read(spec->id).value;
		// A rule counts a choice's entries from 0, as FxGrip's rules do.
		return spec->type == ParamType::Popup ? Value(value.toInt() - 1) : value;
	}
	std::optional<int> optionIndex(std::string_view key, std::string_view option) const override
	{
		const ParamSpec* spec = params_.table().findKey(key);
		const int place = spec == nullptr ? 0 : spec->entryIndex(option);
		return place == 0 ? std::nullopt : std::optional<int>(place - 1);
	}

private:
	const ParamReader& params_;
};

void logFailure(const Error& error, ParameterId param)
{
	systemLog().warning("A visibility rule was not applied: " + Error(error).with("id", std::to_string(param)).describe());
}

}  // namespace

Visibility::Visibility(const std::vector<VisibilityRule>& rules)
{
	for (const VisibilityRule& rule : rules) {
		Entry entry;
		entry.param = rule.param;
		const auto parse = [&](const std::string& text, Rule& out) {
			if (const Error error = Rule::parse(text, out)) {
				problems_.push_back(Error(error).with("id", std::to_string(rule.param)));
			}
		};
		parse(rule.visibleWhen, entry.visible);
		parse(rule.enabledWhen, entry.enabled);
		if (!entry.visible.empty() || !entry.enabled.empty()) {
			entries_.push_back(std::move(entry));
		}
	}
}

void Visibility::paramsDeclared(ParamDeclarations& params)
{
	const auto named = [&](const std::string& key) {
		return std::any_of(entries_.begin(), entries_.end(), [&](const Entry& entry) {
			const auto reads = [&](const Rule& rule) { return std::find(rule.references().begin(), rule.references().end(), key) != rule.references().end(); };
			return reads(entry.visible) || reads(entry.enabled);
		});
	};
	for (ParamSpec& spec : params.specs()) {
		if (!spec.key.empty() && spec.hasValue() && named(spec.key)) {
			spec.notifies = true;
		}
	}
}

Error Visibility::updateParamsUI(ParamAppearance& params, const Instance&) const
{
	// The effect declares itself before the host gives it a log.
	std::call_once(problemsLogged_, [this] {
		for (const Error& problem : problems_) {
			systemLog().warning("A visibility rule does not parse: " + problem.describe());
		}
	});
	const CurrentValues values(params);
	for (const Entry& entry : entries_) {
		const auto apply = [&](const Rule& rule, const auto& change) {
			bool holds = true;
			Error error = rule.evaluate(values, holds);
			if (!error) {
				error = change(holds);
			}
			if (error) {
				logFailure(error, entry.param);
			}
		};
		if (!entry.visible.empty()) {
			apply(entry.visible, [&](bool shows) { return params.hide(entry.param, !shows); });
		}
		if (!entry.enabled.empty() && params.profile().supports(Capability::ParameterEnabledState)) {
			apply(entry.enabled, [&](bool enables) { return params.enable(entry.param, enables); });
		}
	}
	return Error::none();
}

OFXGRIP_AEGRIP_NAMESPACE_END
