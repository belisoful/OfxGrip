// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/TrackerOptionsEditor.hpp>

#include <algorithm>
#include <array>

OFXGRIP_NAMESPACE_BEGIN

namespace {

// In points.
constexpr double kInset = 10;
constexpr double kRowHeight = 20;
constexpr double kRowGap = 6;
constexpr double kLabelWidth = 80;
constexpr double kStepWidth = 24;
constexpr double kValueWidth = 36;
constexpr double kTextRise = 4;
constexpr std::size_t kStatusRow = 4;

struct RowText {
	TrackerOptionRow row;
	const char* label;
	std::array<const char*, 2> buttons;
};

constexpr std::array<RowText, 4> kRows{{
	{TrackerOptionRow::Shape, "Shape", {"Rectangle", "Quadrilateral"}},
	{TrackerOptionRow::Behavior, "Behavior", {"Position", "Position + Scale"}},
	{TrackerOptionRow::Resolution, "Resolution", {"Full", "Half"}},
	{TrackerOptionRow::Smoothing, "Smoothing", {"-", "+"}},
}};

OverlayColor gray(float value, float alpha = 1.0f)
{
	return {value, value, value, alpha};
}

bool within(const RectD& r, const Point2D& p)
{
	return p.x >= r.x1 && p.x < r.x2 && p.y >= r.y1 && p.y < r.y2;
}

}  // namespace

TrackerOptions TrackerOptions::of(const ObjectTrackerData& data) noexcept
{
	return {data.shape, data.behavior, data.resolution, data.smoothing};
}

void TrackerOptions::applyTo(ObjectTrackerData& data) const noexcept
{
	data.shape = shape;
	data.behavior = behavior;
	data.resolution = resolution;
	data.smoothing = smoothing;
}

void TrackerOptionsEditor::setData(const ObjectTrackerData& data)
{
	const TrackerOptions options = TrackerOptions::of(data);
	if (options != options_ || data.sampleCount() != trackedFrames_) {
		options_ = options;
		trackedFrames_ = data.sampleCount();
		redraw();
	}
}

std::string TrackerOptionsEditor::status() const
{
	if (trackedFrames_ == 0) {
		return "Not analyzed";
	}
	return "Tracked " + std::to_string(trackedFrames_) + (trackedFrames_ == 1 ? " frame" : " frames");
}

void TrackerOptionsEditor::commit(const TrackerOptions& options)
{
	if (options == options_) {
		return;
	}
	options_ = options;
	redraw();
	if (onCommit) {
		// The handler may replace itself or set the data.
		const std::function<void(const TrackerOptions&)> call = onCommit;
		call(options);
	}
}

// ---- Geometry -----------------------------------------------------------------------------------

RectD TrackerOptionsEditor::rowBounds(std::size_t row) const noexcept
{
	const double top = size().height - kInset - static_cast<double>(row) * (kRowHeight + kRowGap);
	return {kInset, top - kRowHeight, std::max(kInset, size().width - kInset), top};
}

RectD TrackerOptionsEditor::buttonBounds(TrackerOptionRow row, std::size_t button) const noexcept
{
	const RectD r = rowBounds(static_cast<std::size_t>(row));
	const double left = r.x1 + kLabelWidth;
	const auto place = static_cast<double>(button);
	if (row == TrackerOptionRow::Smoothing) {
		const double at = left + place * (kStepWidth + kValueWidth);
		return {at, r.y1, at + kStepWidth, r.y2};
	}
	const double width = std::max(0.0, r.x2 - left) / 2;
	return {left + place * width, r.y1, left + (place + 1) * width, r.y2};
}

// ---- Editing ------------------------------------------------------------------------------------

TrackerOptions TrackerOptionsEditor::pressed(TrackerOptionRow row, std::size_t button) const noexcept
{
	TrackerOptions next = options_;
	switch (row) {
	case TrackerOptionRow::Shape: next.shape = button == 0 ? TrackerShape::Rectangle : TrackerShape::Quadrilateral; break;
	case TrackerOptionRow::Behavior: next.behavior = button == 0 ? TrackerBehavior::PositionOnly : TrackerBehavior::PositionAndScale; break;
	case TrackerOptionRow::Resolution: next.resolution = button == 0 ? TrackerResolution::Full : TrackerResolution::Half; break;
	case TrackerOptionRow::Smoothing:
		if (button == 0) {
			next.smoothing = std::clamp(options_.smoothing, 1, kMaxSmoothing + 1) - 1;
		} else if (options_.smoothing < kMaxSmoothing) {
			next.smoothing = std::max(options_.smoothing, 0) + 1;
		}
		break;
	}
	return next;
}

void TrackerOptionsEditor::mouseDown(const ViewMouse& mouse)
{
	if (mouse.modifiers.isContextMenu(macConvention)) {
		return;
	}
	for (const RowText& text : kRows) {
		for (std::size_t button = 0; button < text.buttons.size(); ++button) {
			if (within(buttonBounds(text.row, button), mouse.position)) {
				commit(pressed(text.row, button));
				return;
			}
		}
	}
}

std::vector<ViewMenuItem> TrackerOptionsEditor::menu(const Point2D&)
{
	return {{"Reset Options", options_ != TrackerOptions{}, [this] { commit(TrackerOptions{}); }}};
}

// ---- Drawing ------------------------------------------------------------------------------------

void TrackerOptionsEditor::draw(DrawKit& kit)
{
	kit.setStipple(OverlayStipple::Solid);
	kit.setLineWidth(1);
	kit.setColor(gray(0.16f));
	kit.rectangle({0, 0}, {size().width, size().height});

	const auto label = [&kit](const char* text, const RectD& r) {
		kit.setColor(gray(0.65f));
		kit.text(text, {r.x1, r.y1 + kTextRise}, OverlayTextAlign::LeftBottom);
	};
	for (const RowText& text : kRows) {
		label(text.label, rowBounds(static_cast<std::size_t>(text.row)));
		for (std::size_t button = 0; button < text.buttons.size(); ++button) {
			const RectD r = buttonBounds(text.row, button);
			const bool same = pressed(text.row, button) == options_;
			const bool stepper = text.row == TrackerOptionRow::Smoothing;
			// A choice in effect is lit. A step with nowhere to go is dimmed.
			kit.setColor(gray(same && !stepper ? 0.42f : 0.24f));
			kit.rectangle({r.x1 + 1, r.y1}, {r.x2 - 1, r.y2});
			kit.setColor(gray(stepper ? (same ? 0.4f : 0.95f) : (same ? 1.0f : 0.78f)));
			kit.text(text.buttons[button], {(r.x1 + r.x2) / 2, (r.y1 + r.y2) / 2}, OverlayTextAlign::Center);
		}
	}
	const RectD less = buttonBounds(TrackerOptionRow::Smoothing, 0);
	kit.setColor(gray(0.95f));
	kit.text(std::to_string(options_.smoothing), {less.x2 + kValueWidth / 2, (less.y1 + less.y2) / 2}, OverlayTextAlign::Center);

	const RectD last = rowBounds(kStatusRow);
	label("Status", last);
	kit.text(status(), {last.x1 + kLabelWidth, last.y1 + kTextRise}, OverlayTextAlign::LeftBottom);
}

OFXGRIP_NAMESPACE_END
