// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ValueControls.hpp
	@brief The editors of the framework's value types as panels over the layer.

	Introduced in OfxGrip 0.5.0. An effect declares the panel's size and makes the control:

		ramp_ = params.arbitrary<GradientValue>(5, "Ramp").control(kGradientRow.width, kGradientRow.height);
		...
		std::unique_ptr<EffectControl> createControl(ParameterId id, UiParameters& params) const override
		{
			return id == ramp_.id ? makeGradientControl(params, access(params, ramp_)) : nullptr;
		}

	A drag writes the value at every step, so the picture follows.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/EncodedValue.hpp>
#include <ofxgrip/adapters/aegrip/ContentControl.hpp>
#include <ofxgrip/core/CurveSetEditor.hpp>
#include <ofxgrip/core/GradientEditor.hpp>
#include <ofxgrip/core/HistogramEditor.hpp>
#include <ofxgrip/core/NativeWindow.hpp>
#include <ofxgrip/core/TrackerOptionsEditor.hpp>

#include <functional>
#include <memory>
#include <span>
#include <string>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! How a panel reaches its value. */
template <typename T>
struct ValueAccess {
	std::function<T()> read;
	/*! Stores a value. `isEnd` is false for the steps of a drag before its last one. */
	std::function<Error(const T& value, bool isEnd)> write;
};

/*! The access to an arbitrary parameter. */
template <typename T>
ValueAccess<T> access(UiParameters& params, ArbitraryParam<EncodedValue<T>> handle)
{
	return {[&params, handle] { return params.value(handle).data; }, [&params, handle](const T& value, bool) { return params.set(handle, value); }};
}

/*! The access to a text parameter. */
inline ValueAccess<std::string> access(UiParameters& params, TextParam handle)
{
	return {[&params, handle] { return params.value(handle).text; }, [&params, handle](const std::string& value, bool) { return params.set(handle, value); }};
}

/*! The panels' sizes in screen pixels. */
inline constexpr WindowSize kGradientRow{240, 132};
inline constexpr WindowSize kHistogramRow{240, 170};
inline constexpr WindowSize kTrackerRow = TrackerOptionsEditor::kPreferredSize;
inline constexpr WindowSize kTextRow{200, 20};
WindowSize curvesRow(std::size_t channels) noexcept;

std::unique_ptr<EffectControl> makeGradientControl(UiParameters& params, ValueAccess<GradientData> value);
/*! `channels` names the curves and their labels, from the top. */
std::unique_ptr<EffectControl> makeCurvesControl(UiParameters& params, std::span<const CurveChannel> channels, ValueAccess<CurveSet> value);
std::unique_ptr<EffectControl> makeHistogramControl(UiParameters& params, ValueAccess<HistogramLevels> value);
/*! Edits the options of a tracker and leaves its samples. */
std::unique_ptr<EffectControl> makeTrackerControl(UiParameters& params, ValueAccess<ObjectTrackerData> value);
/*! Shows a text's first line in a box. The host's own text field edits a text parameter, so the adapter makes
    no control for one and never asks for this. In a control of the effect's own it shows the text and edits
    nothing: `write` never runs. */
std::unique_ptr<EffectControl> makeTextControl(UiParameters& params, std::string title, bool multiline, ValueAccess<std::string> value);

OFXGRIP_AEGRIP_NAMESPACE_END
