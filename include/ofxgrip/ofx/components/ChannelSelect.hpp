// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ChannelSelect.hpp
	@brief The block that limits an effect to the channels the user picks.

	Introduced in OfxGrip 0.5.0. A channel the user turns off keeps the source's value.
*/
#pragma once

#include <ofxgrip/ofx/api/Names.hpp>
#include <ofxgrip/ofx/components/Component.hpp>
#include <ofxgrip/ofx/components/Priority.hpp>
#include <ofxgrip/ofx/effect/ParamDeclaration.hpp>

#include <array>
#include <string>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

struct ChannelSelectOptions {
	std::string source{kClipSource};
	/*! In the order red, green, blue, alpha. */
	std::array<bool, 4> defaults{true, true, true, true};
	GroupParam parent{};
};

class ChannelSelect : public Component {
public:
	explicit ChannelSelect(ChannelSelectOptions options = {}) : options_(std::move(options)) {}

	/*! The channels the effect changes. */
	std::array<bool, 4> channels(const RenderSnapshot& snapshot) const;

	int priority() const noexcept override { return kPriorityChannelSelect; }
	void describe(ContextDescriptor& context) override;
	bool rendersOn(GpuApi api) const override;
	/*! The source, when every channel is off. */
	void identity(ImageEffect& effect, const IsIdentityArgs& args, const RenderSnapshot& snapshot, std::optional<Identical>& answer) override;
	Error rendered(ImageEffect& effect, RenderFrame& frame) override;

private:
	ChannelSelectOptions options_;
	std::array<BooleanParam, 4> channels_;
	bool hasSource_{false};
};

OFXGRIP_NAMESPACE_END
