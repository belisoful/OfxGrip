// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/ValueControls.hpp>

#include <ofxgrip/adapters/aegrip/RowContent.hpp>
#include <ofxgrip/adapters/aegrip/SystemServices.hpp>

#include <algorithm>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

/*! Writes a value in an event that takes one. A drag that another panel cut off wrote its last step
    already. */
template <typename T>
std::function<void(const T&)> writing(UiParameters& params, const std::function<Error(const T&, bool)>& write, bool isEnd)
{
	return [&params, write, isEnd](const T& value) {
		if (!params.isWritable()) {
			return;
		}
		if (Error error = write(value, isEnd)) {
			systemLog().warning("A panel did not store its value: " + error.describe());
		}
	};
}

}  // namespace

WindowSize curvesRow(std::size_t channels) noexcept
{
	constexpr double kStrip = 94;
	// A row is at most 4096 pixels high.
	constexpr std::size_t kMostStrips = 43;
	return {240, static_cast<double>(std::clamp<std::size_t>(channels, 1, kMostStrips)) * kStrip};
}

std::unique_ptr<EffectControl> makeGradientControl(UiParameters& params, ValueAccess<GradientData> value)
{
	auto editor = std::make_shared<GradientEditor>();
	editor->onEdit = writing<GradientData>(params, value.write, false);
	editor->onCommit = writing<GradientData>(params, value.write, true);
	return std::make_unique<ContentControl>(params, editor, [shown = editor.get(), read = std::move(value.read)] { shown->setGradient(read()); });
}

std::unique_ptr<EffectControl> makeCurvesControl(UiParameters& params, std::span<const CurveChannel> channels, ValueAccess<CurveSet> value)
{
	auto editor = std::make_shared<CurveSetEditor>(channels);
	editor->onEdit = writing<CurveSet>(params, value.write, false);
	editor->onCommit = writing<CurveSet>(params, value.write, true);
	return std::make_unique<ContentControl>(params, editor, [shown = editor.get(), read = std::move(value.read)] { shown->setCurves(read()); });
}

std::unique_ptr<EffectControl> makeHistogramControl(UiParameters& params, ValueAccess<HistogramLevels> value)
{
	auto editor = std::make_shared<HistogramEditor>();
	editor->onEdit = writing<HistogramLevels>(params, value.write, false);
	editor->onCommit = writing<HistogramLevels>(params, value.write, true);
	return std::make_unique<ContentControl>(params, editor, [shown = editor.get(), read = std::move(value.read)] { shown->setLevels(read()); });
}

std::unique_ptr<EffectControl> makeTrackerControl(UiParameters& params, ValueAccess<ObjectTrackerData> value)
{
	auto editor = std::make_shared<TrackerOptionsEditor>();
	editor->onCommit = [read = value.read, write = writing<ObjectTrackerData>(params, value.write, true)](const TrackerOptions& options) {
		ObjectTrackerData data = read();
		options.applyTo(data);
		write(data);
	};
	return std::make_unique<ContentControl>(params, editor, [shown = editor.get(), read = std::move(value.read)] { shown->setData(read()); });
}

std::unique_ptr<EffectControl> makeTextControl(UiParameters& params, std::string title, bool multiline, ValueAccess<std::string> value)
{
	auto row = std::make_shared<TextRow>();
	row->title = std::move(title);
	row->multiline = multiline;
	return std::make_unique<ContentControl>(params, row, [shown = row.get(), read = std::move(value.read)] { shown->setText(read()); });
}

OFXGRIP_AEGRIP_NAMESPACE_END
