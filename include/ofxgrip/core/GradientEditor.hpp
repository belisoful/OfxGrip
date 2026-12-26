// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  GradientEditor.hpp
	@brief An editor for a gradient: the ramp, its stops and midpoints, and the selected stop's color.

	Introduced in OfxGrip 0.5.0. FxPlug's hosts draw their own gradient control. OpenFX has none, so
	this editor shows a gradient parameter in the plug-in's window. The ramp is drawn from
	`GradientData::colorAt`, which a render samples too.

	- A click on a stop selects it, and a drag moves it. A click elsewhere on the ramp or in the strip
	  under it adds a stop with the ramp's color there.
	- A drag on a diamond moves the midpoint between two stops. A double click centers it.
	- The four sliders set the selected stop's red, green, blue, and alpha. They show when the view is
	  tall enough.
	- Alt (Option) slows a drag to a tenth of the mouse's travel.
	- The delete modifier's click (Command on macOS, Control elsewhere), the Delete key, a drag far
	  below or above the view, and the contextual menu each remove a stop. The last stop stays.
*/
#pragma once

#include <ofxgrip/core/Gradient.hpp>
#include <ofxgrip/core/ViewContent.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The editor. Introduced in OfxGrip 0.5.0. */
class GradientEditor final : public ViewContent {
public:
	/*! Starts with `GradientData::blackToWhite`. */
	GradientEditor();

	const GradientData& gradient() const noexcept { return gradient_; }
	/*! Shows a gradient without reporting an edit. The selection stays where the gradient still has
	    the stop. */
	void setGradient(const GradientData& gradient);
	std::optional<std::size_t> selectedStop() const noexcept { return selected_; }

	/*! Runs on every step of a drag, for live feedback. */
	std::function<void(const GradientData&)> onEdit;
	/*! Runs when an edit ends: one undo step. A press that changes nothing reports nothing. */
	std::function<void(const GradientData&)> onCommit;
	/*! The modifier convention the editor reads. */
	bool macConvention{kOverlayMacConvention};

	/*! The part of the view the ramp covers. */
	RectD rampBounds() const noexcept;
	/*! The center of a stop's handle. */
	Point2D stopPosition(std::size_t index) const noexcept;
	/*! The center of the diamond between a stop and the next. */
	Point2D midpointPosition(std::size_t index) const noexcept;
	bool showsSliders() const noexcept;
	/*! The track of a color slider: 0 red, 1 green, 2 blue, 3 alpha. */
	RectD sliderBounds(std::size_t component) const noexcept;

	void draw(DrawKit& kit) override;
	void mouseDown(const ViewMouse& mouse) override;
	void mouseDragged(const ViewMouse& mouse) override;
	void mouseUp(const ViewMouse& mouse) override;
	bool keyDown(int keySymbol, OverlayModifiers modifiers) override;
	std::vector<ViewMenuItem> menu(const Point2D& position) override;

private:
	enum class Part : std::uint8_t { None = 0, Stop, Midpoint, Slider };

	double locationAt(double x) const noexcept;
	std::optional<std::size_t> stopAt(const Point2D& position) const noexcept;
	std::optional<std::size_t> midpointAt(const Point2D& position) const noexcept;
	std::optional<std::size_t> sliderAt(const Point2D& position) const noexcept;
	bool removable(std::optional<std::size_t> index) const noexcept;
	void moveDragged();
	void replace(std::vector<GradientStop> stops);
	void removeStop(std::size_t index);
	/*! Replaces the stops as one whole edit. */
	void commit(std::vector<GradientStop> stops);
	void report(const std::function<void(const GradientData&)>& handler) const;
	void drawStops(DrawKit& kit) const;
	void drawSliders(DrawKit& kit) const;

	GradientData gradient_;
	std::optional<std::size_t> selected_;
	Part part_{Part::None};
	/*! The dragged midpoint's stop, or the dragged slider's component. */
	std::size_t index_{0};
	/*! From a press until its release, unless the press was a whole edit. */
	bool pressed_{false};
	/*! The gradient at the press, to tell whether the drag changed it. */
	GradientData atPress_;
	/*! Where the dragged part is taken to be. A slowed drag moves it less than the mouse. */
	Point2D dragPosition_;
	Point2D lastMouse_;
};

OFXGRIP_NAMESPACE_END
