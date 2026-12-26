// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Debug.hpp
	@brief The feature that shows a debug menu, whose rows reveal hidden parameters during development
	       and hide them again.

	Introduced in OfxGrip 0.5.0. The menu is a choice named `ofxgrip_debug`. A picked row runs, and the
	menu returns to the first row. A native effect gets the parameter where it adds the feature, so a
	release build leaves the feature out.
*/
#pragma once

#include <ofxgrip/core/ParameterType.hpp>
#include <ofxgrip/ofx/components/Component.hpp>
#include <ofxgrip/ofx/features/Licensing.hpp>

#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The key of the row that forgets the full project size the framework inferred on Resolve
    (Q-RESOLVE-041, `TimeService::resetProjectReference`). Introduced in OfxGrip 0.5.0. */
inline constexpr std::string_view kDebugMenuKeyResetProjectSize = "resetProjectSize";

class Debug : public Component {
public:
	static constexpr const char* kParamName = "ofxgrip_debug";
	static constexpr int kPriority = -12;

	/*! `keepHidden` names the parameters a reveal leaves hidden, beside the framework's own.
	    `licensing` adds the rows that force a license status. */
	explicit Debug(std::set<std::string> keepHidden = {}, bool licensing = false) : keepHidden_(std::move(keepHidden)), licensing_(licensing) {}

	int priority() const noexcept override { return kPriority; }
	void describe(ContextDescriptor& context) override;
	Error created(ImageEffect& effect) override;
	void destroyed(ImageEffect& effect) noexcept override;
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override;

	/*! Whether the parameters are revealed now. */
	bool debugMode() const noexcept { return debugMode_; }
	/*! The parameters the menu shows until it hides them, in the order it showed them. */
	const std::vector<std::string>& revealed() const noexcept { return revealed_; }
	/*! Shows every hidden parameter except the ones that stay hidden. `WrongPhase` outside an
	    instance's life, here and in `hide`. */
	Error reveal();
	/*! Hides the parameters the reveal showed. */
	Error hide();

	/*! The rows of the menu, with a key for each. */
	static std::vector<ChoiceOption> rows(bool licensing);

private:
	std::set<std::string> keepHidden_;
	bool licensing_;
	bool debugMode_{false};
	std::vector<std::string> revealed_;
	ImageEffect* effect_{nullptr};
};

OFXGRIP_NAMESPACE_END
