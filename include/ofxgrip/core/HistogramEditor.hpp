// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  HistogramEditor.hpp
	@brief An editor for histogram levels: a graph per channel, with markers for its five levels.

	Introduced in OfxGrip 0.5.0. FxPlug's hosts draw their own histogram control. OpenFX has none, so
	this editor shows a histogram parameter in the plug-in's window.

	- The row at the top picks the channel.
	- The markers under the graph are black in, gamma, and white in. The gamma marker is the input
	  that comes out halfway.
	- The markers under the lower ramp are black out and white out. They may cross, which inverts the
	  channel.
	- A double click on a marker puts its level back. The contextual menu puts back a channel or all
	  of them.
	- Alt (Option) slows a drag to a tenth of the mouse's travel.
	- The line over the graph is `ChannelLevels::apply`, which a render uses too.

	The editor has no image of its own. An effect that measures one passes the bars with
	`setDistribution`.
*/
#pragma once

#include <ofxgrip/core/Histogram.hpp>
#include <ofxgrip/core/ViewContent.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! One level of a channel. Introduced in OfxGrip 0.5.0. */
enum class HistogramLevel : std::uint8_t {
	BlackIn = 0,
	Gamma,
	WhiteIn,
	BlackOut,
	WhiteOut,
};

/*! The editor. Introduced in OfxGrip 0.5.0. */
class HistogramEditor final : public ViewContent {
public:
	/*! The range a drag holds gamma to. */
	static constexpr double kMinGamma = 0.1;
	static constexpr double kMaxGamma = 10;
	/*! The least distance a drag leaves between black in and white in. */
	static constexpr double kMinInputRange = 0.01;

	const HistogramLevels& levels() const noexcept { return levels_; }
	/*! Shows levels without reporting an edit. */
	void setLevels(const HistogramLevels& levels);
	HistogramChannel channel() const noexcept { return channel_; }
	void setChannel(HistogramChannel channel);
	/*! The bars behind a channel's graph, from the darkest value to the brightest, in any unit. The
	    tallest fills the graph. */
	void setDistribution(HistogramChannel channel, std::vector<float> bars);

	/*! Runs on every step of a drag, for live feedback. */
	std::function<void(const HistogramLevels&)> onEdit;
	/*! Runs when an edit ends: one undo step. A press that changes nothing reports nothing. */
	std::function<void(const HistogramLevels&)> onCommit;
	/*! The modifier convention the editor reads. */
	bool macConvention{kOverlayMacConvention};

	RectD graphBounds() const noexcept;
	/*! The ramp of output values. */
	RectD outputBounds() const noexcept;
	/*! The button of a channel. */
	RectD channelBounds(HistogramChannel channel) const noexcept;
	/*! The center of a marker. */
	Point2D markerPosition(HistogramLevel level) const noexcept;

	void draw(DrawKit& kit) override;
	void mouseDown(const ViewMouse& mouse) override;
	void mouseDragged(const ViewMouse& mouse) override;
	void mouseUp(const ViewMouse& mouse) override;
	std::vector<ViewMenuItem> menu(const Point2D& position) override;

private:
	/*! The level's place along the graph or the output ramp, 0 to 1 for a level a drag can set. */
	double fraction(HistogramLevel level) const noexcept;
	void setFraction(HistogramLevel level, double fraction) noexcept;
	/*! The marker nearest a position, or none within reach. */
	bool markerAt(const Point2D& position, HistogramLevel& out) const noexcept;
	void commit(const HistogramLevels& levels);
	void report(const std::function<void(const HistogramLevels&)>& handler) const;
	std::string readout() const;

	HistogramLevels levels_;
	HistogramChannel channel_{HistogramChannel::RGB};
	std::array<std::vector<float>, HistogramLevels::kChannelCount> bars_;
	/*! The marker last pressed, which the readout describes. */
	HistogramLevel active_{HistogramLevel::Gamma};
	bool dragging_{false};
	HistogramLevels atPress_;
	double dragX_{0};
	double lastX_{0};
};

OFXGRIP_NAMESPACE_END
