// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  TrackerOptionsEditor.hpp
	@brief An editor for an object tracker's options, with the state of its analysis.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripObjectTrackerView`. A row each sets the
	shape, the behavior, the resolution, and the smoothing. The last row tells how many frames the
	analysis tracked.

	An edit reports the options alone. The handler reads the parameter's current value, applies the
	options, and writes it back, so an edit never puts back samples an analysis has replaced:

	    editor->onCommit = [=](const TrackerOptions& options) {
	    	ObjectTrackerData data = read();
	    	options.applyTo(data);
	    	write(data);
	    };
*/
#pragma once

#include <ofxgrip/core/ObjectTrackerData.hpp>
#include <ofxgrip/core/ViewContent.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The options of a tracker the editor sets. Introduced in OfxGrip 0.5.0. */
struct TrackerOptions {
	TrackerShape shape{TrackerShape::Rectangle};
	TrackerBehavior behavior{TrackerBehavior::PositionAndScale};
	TrackerResolution resolution{TrackerResolution::Full};
	int smoothing{0};

	static TrackerOptions of(const ObjectTrackerData& data) noexcept;
	/*! Sets the options and leaves the region, the links, and the samples. */
	void applyTo(ObjectTrackerData& data) const noexcept;
	bool operator==(const TrackerOptions&) const = default;
};

/*! One row of options. Introduced in OfxGrip 0.5.0. */
enum class TrackerOptionRow : std::uint8_t {
	Shape = 0,
	Behavior,
	Resolution,
	Smoothing,
};

/*! The editor. Introduced in OfxGrip 0.5.0. */
class TrackerOptionsEditor final : public ViewContent {
public:
	/*! The greatest smoothing a press sets. A greater value in the data stays until an edit. */
	static constexpr int kMaxSmoothing = 10;
	/*! The size that shows every row. */
	static constexpr WindowSize kPreferredSize{340, 142};

	const TrackerOptions& options() const noexcept { return options_; }
	/*! Shows a tracker's options and its tracked frame count without reporting an edit. */
	void setData(const ObjectTrackerData& data);

	/*! Runs after each edit: one undo step. A press that changes nothing reports nothing. */
	std::function<void(const TrackerOptions&)> onCommit;

	/*! A row's buttons: its two choices, or less and more for the smoothing. */
	RectD buttonBounds(TrackerOptionRow row, std::size_t button) const noexcept;
	std::string status() const;

	void draw(DrawKit& kit) override;
	void mouseDown(const ViewMouse& mouse) override;
	std::vector<ViewMenuItem> menu(const Point2D& position) override;

	/*! The modifier convention the editor reads. */
	bool macConvention{kOverlayMacConvention};

private:
	/*! The options after a press on a button. */
	TrackerOptions pressed(TrackerOptionRow row, std::size_t button) const noexcept;
	RectD rowBounds(std::size_t row) const noexcept;
	void commit(const TrackerOptions& options);

	TrackerOptions options_;
	std::size_t trackedFrames_{0};
};

OFXGRIP_NAMESPACE_END
