// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Visibility.hpp
	@brief The feature that hides and disables parameters by rules over the values of others.

	Introduced in OfxGrip 0.5.0. The rules use the language of `Rules.hpp`, and name parameters by
	their OpenFX names. A rule compares a choice with an option's value, or with its label when the
	option has none. Every rule runs on creation and on a sync. A change runs the rules that name the
	changed parameter.

	@code
	context.add<ofxgrip::Visibility>(std::vector<ofxgrip::VisibilityRule>{
		{"softness", "mode == 'Soft'", ""},
		{"amount", "", "!bypass"},
	});
	@endcode

	A host that cannot hide a parameter after the description (Q-NUKE-010) gets it disabled.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Rules.hpp>
#include <ofxgrip/ofx/components/Component.hpp>

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! When a parameter shows, and when it takes edits. An empty rule leaves that alone. */
struct VisibilityRule {
	std::string param;
	std::string visibleWhen;
	std::string enabledWhen;
};

class Visibility : public Component {
public:
	/*! After the features that load what they keep. */
	static constexpr int kPriority = -17;

	explicit Visibility(const std::vector<VisibilityRule>& rules);

	int priority() const noexcept override { return kPriority; }
	Error created(ImageEffect& effect) override;
	void destroyed(ImageEffect& effect) noexcept override;
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override;
	Error syncPrivateData(ImageEffect& effect) override;

	/*! Runs every rule, and returns the first error. `WrongPhase` outside an instance's life. */
	Error applyAll();
	/*! Runs the rules that name a parameter. */
	Error applyDependents(std::string_view name);
	/*! The parameters with rules, in the order they were given. */
	const std::vector<std::string>& ruled() const noexcept { return ruled_; }
	/*! The rules that do not parse, by parameter. They are ignored. */
	const std::map<std::string, std::string>& parseFailures() const noexcept { return parseFailures_; }

private:
	struct Entry {
		Rule visible;
		Rule enabled;
	};
	Error apply(const std::string& name, const Entry& entry);

	std::vector<std::string> ruled_;
	std::map<std::string, Entry> entries_;
	std::map<std::string, std::set<std::string>, std::less<>> dependents_;
	std::map<std::string, std::string> parseFailures_;
	std::vector<std::string> warnings_;
	ImageEffect* effect_{nullptr};
};

OFXGRIP_NAMESPACE_END
