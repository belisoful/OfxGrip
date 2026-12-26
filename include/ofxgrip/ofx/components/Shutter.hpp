// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Shutter.hpp
	@brief The block that gives an effect the times of a motion blur.

	Introduced in OfxGrip 0.5.0. The effect draws its image at each time of `times` and averages the
	results. The parameters of another time come from `ImageEffect::snapshotAt`. A clip the options
	name is read over the open interval, and `RenderFrame::inputAt` returns its frames.
*/
#pragma once

#include <ofxgrip/ofx/components/Component.hpp>
#include <ofxgrip/ofx/effect/ParamDeclaration.hpp>

#include <string>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

struct ShutterOptions {
	/*! In frames. */
	double defaultShutter{0.5};
	int defaultSamples{8};
	int maximumSamples{64};
	/*! The clips the effect reads at the times of the shutter. One the context lacks is skipped. */
	std::vector<std::string> clips;
	GroupParam parent{};
};

class Shutter : public Component {
public:
	enum class Phase : std::uint8_t {
		Centered = 0,  /*!< Half before the frame's time and half after. */
		Start,         /*!< Opens at the frame's time. */
		End,           /*!< Closes at the frame's time. */
		Custom,        /*!< Opens at the offset the user sets. */
	};

	explicit Shutter(ShutterOptions options = {}) : options_(std::move(options)) {}

	/*! When the shutter opens and closes for a frame. */
	FrameRange interval(const RenderSnapshot& snapshot, Time time) const;
	/*! The times to draw, in order, at the middle of equal parts of the interval. A closed shutter
	    gives the frame's own time. */
	std::vector<Time> times(const RenderSnapshot& snapshot, Time time) const;

	void describe(ContextDescriptor& context) override;
	Error created(ImageEffect& effect) override;
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override;
	void framesNeeded(ImageEffect& effect, Time time, const RenderSnapshot& snapshot, std::optional<ClipFrames>& answer) override;

private:
	Error showOffset(ImageEffect& effect) const;
	ShutterOptions options_;
	std::vector<std::string> clips_;
	DoubleParam shutter_;
	ChoiceParam phase_;
	DoubleParam offset_;
	IntegerParam samples_;
};

OFXGRIP_NAMESPACE_END
