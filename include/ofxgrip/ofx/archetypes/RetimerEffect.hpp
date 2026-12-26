// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  RetimerEffect.hpp
	@brief The base of an effect that shows its input at another time.

	Introduced in OfxGrip 0.5.0. The effect runs in the Retimer context, where the host states the
	time of the source. An effect that finds the time itself adds the Filter context in `configure`
	and overrides `sourceTime`. A time on a frame shows that frame without a render. The default
	render between two frames blends them.
*/
#pragma once

#include <ofxgrip/ofx/effect/ImageEffect.hpp>

OFXGRIP_NAMESPACE_BEGIN

class RetimerEffect : public ImageEffect {
public:
	void describe(EffectDescriptor& effect) final;
	void describeInContext(ContextDescriptor& context) final;
	std::optional<ClipFrames> framesNeeded(Time time, const RenderSnapshot& snapshot) override;
	std::optional<Identical> identity(const IsIdentityArgs& args, const RenderSnapshot& snapshot) override;
	Error render(RenderFrame& frame) final;

protected:
	/*! Fills in the rest of the effect descriptor. It may change what the base set. */
	virtual void configure(EffectDescriptor& effect) = 0;
	virtual void declare(ContextDescriptor& context) { (void)context; }
	/*! The time of the source the frame shows. The default is the host's, and the frame's own time
	    outside the Retimer context. */
	virtual Time sourceTime(const RenderSnapshot& snapshot) const;
	/*! Renders a time between two frames. `amount` is above 0 and below 1, unless a host renders an
	    identity. Where the source has one of the two frames, it stands for both. */
	virtual Error blend(RenderFrame& frame, const InputImage& before, const InputImage& after, double amount);
};

OFXGRIP_NAMESPACE_END
