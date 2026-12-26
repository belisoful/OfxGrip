// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/GradientEditor.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

// In points.
constexpr double kInset = 10;
constexpr double kStripHeight = 18;
constexpr double kHandleHalf = 5;
constexpr double kDiamondHalf = 4;
constexpr double kHitRadius = 7;
constexpr double kRemoveMargin = 40;
constexpr double kSliderRow = 18;
constexpr double kSliderTrack = 6;
constexpr double kSliderLabel = 14;
constexpr double kSliderValue = 34;
constexpr double kLeastRamp = 16;
constexpr double kSlowDragScale = 0.1;
constexpr std::size_t kComponents = 4;

OverlayColor gray(float value, float alpha = 1.0f)
{
	return {value, value, value, alpha};
}

OverlayColor shown(const RGBA& color)
{
	const auto channel = [](double value) { return static_cast<float>(std::clamp(value, 0.0, 1.0)); };
	return {channel(color.r), channel(color.g), channel(color.b), channel(color.a)};
}

double component(const RGBA& color, std::size_t index)
{
	return std::array<double, kComponents>{color.r, color.g, color.b, color.a}[index];
}

RGBA withComponent(RGBA color, std::size_t index, double value)
{
	switch (index) {
	case 0: color.r = value; break;
	case 1: color.g = value; break;
	case 2: color.b = value; break;
	default: color.a = value; break;
	}
	return color;
}

bool within(const RectD& r, const Point2D& p)
{
	return p.x >= r.x1 && p.x <= r.x2 && p.y >= r.y1 && p.y <= r.y2;
}

void drawChecker(DrawKit& kit, const RectD& r)
{
	constexpr double square = 6;
	kit.setColor(gray(0.55f));
	kit.rectangle({r.x1, r.y1}, {r.x2, r.y2});
	kit.setColor(gray(0.35f));
	for (int row = 0; r.y1 + row * square < r.y2; ++row) {
		for (int column = row % 2; r.x1 + column * square < r.x2; column += 2) {
			const Point2D corner{r.x1 + column * square, r.y1 + row * square};
			kit.rectangle(corner, {std::min(corner.x + square, r.x2), std::min(corner.y + square, r.y2)});
		}
	}
}

/*! A horizontal ramp of colors, one rectangle a band. */
template <typename ColorAt>
void drawRamp(DrawKit& kit, const RectD& r, int bands, const ColorAt& colorAt)
{
	const double width = r.x2 - r.x1;
	for (int band = 0; band < bands; ++band) {
		kit.setColor(shown(colorAt((band + 0.5) / bands)));
		kit.rectangle({r.x1 + width * band / bands, r.y1}, {r.x1 + width * (band + 1) / bands, r.y2});
	}
}

void leftCenteredText(DrawKit& kit, const std::string& text, const Point2D& at)
{
	kit.text(text, {at.x, at.y - kit.textSize(text).y / 2}, OverlayTextAlign::LeftBottom);
}

void outline(DrawKit& kit, const RectD& r)
{
	kit.lineLoop({{r.x1, r.y1}, {r.x2, r.y1}, {r.x2, r.y2}, {r.x1, r.y2}});
}

}  // namespace

GradientEditor::GradientEditor() : gradient_(GradientData::blackToWhite()) {}

void GradientEditor::setGradient(const GradientData& gradient)
{
	if (gradient == gradient_) {
		return;
	}
	replace(gradient.stops());
}

void GradientEditor::replace(std::vector<GradientStop> stops)
{
	gradient_ = GradientData(std::move(stops));
	if (selected_ && *selected_ >= gradient_.stops().size()) {
		selected_.reset();
	}
	redraw();
}

void GradientEditor::report(const std::function<void(const GradientData&)>& handler) const
{
	if (handler) {
		// The handler may replace itself or set the gradient.
		const std::function<void(const GradientData&)> call = handler;
		const GradientData gradient = gradient_;
		call(gradient);
	}
}

void GradientEditor::commit(std::vector<GradientStop> stops)
{
	const GradientData before = gradient_;
	replace(std::move(stops));
	if (gradient_ != before) {
		report(onCommit);
	}
}

// ---- Geometry -----------------------------------------------------------------------------------

bool GradientEditor::showsSliders() const noexcept
{
	return size().height >= 2 * kInset + kStripHeight + kLeastRamp + kComponents * kSliderRow;
}

RectD GradientEditor::rampBounds() const noexcept
{
	const double bottom = kInset + kStripHeight + (showsSliders() ? static_cast<double>(kComponents) * kSliderRow : 0.0);
	return {kInset, bottom, std::max(kInset, size().width - kInset), std::max(bottom, size().height - kInset)};
}

RectD GradientEditor::sliderBounds(std::size_t index) const noexcept
{
	const double middle = kInset + (static_cast<double>(kComponents - 1 - std::min(index, kComponents - 1)) + 0.5) * kSliderRow;
	const double left = kInset + kSliderLabel;
	return {left, middle - kSliderTrack / 2, std::max(left, size().width - kInset - kSliderValue), middle + kSliderTrack / 2};
}

double GradientEditor::locationAt(double x) const noexcept
{
	const RectD ramp = rampBounds();
	const double width = ramp.x2 - ramp.x1;
	return width > 0 ? std::clamp((x - ramp.x1) / width, 0.0, 1.0) : 0.0;
}

Point2D GradientEditor::stopPosition(std::size_t index) const noexcept
{
	const RectD ramp = rampBounds();
	const std::vector<GradientStop>& stops = gradient_.stops();
	const double location = index < stops.size() ? stops[index].location : 0.0;
	return {ramp.x1 + location * (ramp.x2 - ramp.x1), ramp.y1 - kStripHeight / 2};
}

Point2D GradientEditor::midpointPosition(std::size_t index) const noexcept
{
	const Point2D left = stopPosition(index);
	const std::vector<GradientStop>& stops = gradient_.stops();
	if (index + 1 >= stops.size()) {
		return left;
	}
	return {left.x + stops[index].midpoint * (stopPosition(index + 1).x - left.x), left.y};
}

std::optional<std::size_t> GradientEditor::stopAt(const Point2D& position) const noexcept
{
	const auto reached = [&](std::size_t index) {
		const Point2D at = stopPosition(index);
		return std::abs(at.x - position.x) <= kHitRadius && std::abs(at.y - position.y) <= kStripHeight / 2;
	};
	// The selected stop comes first, and then the stop drawn on top.
	if (selected_ && reached(*selected_)) {
		return selected_;
	}
	for (std::size_t i = gradient_.stops().size(); i-- > 0;) {
		if (reached(i)) {
			return i;
		}
	}
	return std::nullopt;
}

std::optional<std::size_t> GradientEditor::midpointAt(const Point2D& position) const noexcept
{
	for (std::size_t i = 0; i + 1 < gradient_.stops().size(); ++i) {
		const Point2D at = midpointPosition(i);
		if (std::abs(at.x - position.x) <= kHitRadius && std::abs(at.y - position.y) <= kStripHeight / 2) {
			return i;
		}
	}
	return std::nullopt;
}

std::optional<std::size_t> GradientEditor::sliderAt(const Point2D& position) const noexcept
{
	if (!showsSliders()) {
		return std::nullopt;
	}
	for (std::size_t i = 0; i < kComponents; ++i) {
		const RectD track = sliderBounds(i);
		const double reach = (kSliderRow - kSliderTrack) / 2;
		if (within({track.x1 - kHitRadius, track.y1 - reach, track.x2 + kHitRadius, track.y2 + reach}, position)) {
			return i;
		}
	}
	return std::nullopt;
}

// ---- Editing ------------------------------------------------------------------------------------

bool GradientEditor::removable(std::optional<std::size_t> index) const noexcept
{
	return index && *index < gradient_.stops().size() && gradient_.stops().size() > 1;
}

void GradientEditor::removeStop(std::size_t index)
{
	std::vector<GradientStop> stops = gradient_.stops();
	stops.erase(stops.begin() + static_cast<std::ptrdiff_t>(index));
	selected_.reset();
	replace(std::move(stops));
}

void GradientEditor::mouseDown(const ViewMouse& mouse)
{
	if (mouse.modifiers.isContextMenu(macConvention)) {
		return;
	}
	pressed_ = true;
	atPress_ = gradient_;
	part_ = Part::None;
	dragPosition_ = mouse.position;
	lastMouse_ = mouse.position;
	const std::optional<std::size_t> stop = stopAt(mouse.position);
	if (mouse.modifiers.isDeleteClick(macConvention)) {
		pressed_ = false;
		if (removable(stop)) {
			removeStop(*stop);
			report(onCommit);
		}
		return;
	}
	if (stop) {
		part_ = Part::Stop;
		selected_ = stop;
		dragPosition_.x = stopPosition(*stop).x;
		redraw();
		return;
	}
	if (const std::optional<std::size_t> midpoint = midpointAt(mouse.position)) {
		if (mouse.clicks == 2) {
			pressed_ = false;
			std::vector<GradientStop> stops = gradient_.stops();
			stops[*midpoint].midpoint = 0.5;
			commit(std::move(stops));
			return;
		}
		part_ = Part::Midpoint;
		index_ = *midpoint;
		dragPosition_.x = midpointPosition(*midpoint).x;
		return;
	}
	if (const std::optional<std::size_t> slider = sliderAt(mouse.position)) {
		if (selected_) {
			part_ = Part::Slider;
			index_ = *slider;
			moveDragged();
		}
		return;
	}
	const RectD ramp = rampBounds();
	if (!within({ramp.x1 - kInset, ramp.y1 - kStripHeight, ramp.x2 + kInset, ramp.y2}, mouse.position)) {
		return;
	}
	const double location = locationAt(mouse.position.x);
	std::vector<GradientStop> stops = gradient_.stops();
	const auto next = std::upper_bound(stops.begin(), stops.end(), location, [](double at, const GradientStop& s) { return at < s.location; });
	selected_ = static_cast<std::size_t>(next - stops.begin());
	stops.insert(next, {location, gradient_.colorAt(location), 0.5});
	part_ = Part::Stop;
	replace(std::move(stops));
	report(onEdit);
}

void GradientEditor::moveDragged()
{
	std::vector<GradientStop> stops = gradient_.stops();
	switch (part_) {
	case Part::None: return;
	case Part::Stop: {
		if (!selected_ || *selected_ >= stops.size()) {
			return;
		}
		const std::size_t from = *selected_;
		GradientStop moved = stops[from];
		moved.location = locationAt(dragPosition_.x);
		stops.erase(stops.begin() + static_cast<std::ptrdiff_t>(from));
		// The moved stop passes a neighbor only once it is beyond it.
		std::size_t to = 0;
		while (to < stops.size() && (stops[to].location < moved.location || (to < from && stops[to].location == moved.location))) {
			++to;
		}
		stops.insert(stops.begin() + static_cast<std::ptrdiff_t>(to), moved);
		selected_ = to;
		break;
	}
	case Part::Midpoint: {
		if (index_ + 1 >= stops.size()) {
			return;
		}
		const double left = stopPosition(index_).x;
		const double span = stopPosition(index_ + 1).x - left;
		if (span <= 0) {
			return;
		}
		stops[index_].midpoint = std::clamp((dragPosition_.x - left) / span, 0.0, 1.0);
		break;
	}
	case Part::Slider: {
		const RectD track = sliderBounds(index_);
		if (!selected_ || *selected_ >= stops.size() || track.x2 <= track.x1) {
			return;
		}
		RGBA& color = stops[*selected_].color;
		color = withComponent(color, index_, std::clamp((dragPosition_.x - track.x1) / (track.x2 - track.x1), 0.0, 1.0));
		break;
	}
	}
	const GradientData before = gradient_;
	replace(std::move(stops));
	if (gradient_ != before) {
		report(onEdit);
	}
}

void GradientEditor::mouseDragged(const ViewMouse& mouse)
{
	if (part_ == Part::None) {
		return;
	}
	// The scaled steps add up, so pressing or releasing Alt during a drag never makes the part jump.
	const double scale = mouse.modifiers.isFineDrag() ? kSlowDragScale : 1.0;
	dragPosition_.x += (mouse.position.x - lastMouse_.x) * scale;
	dragPosition_.y += (mouse.position.y - lastMouse_.y) * scale;
	const bool moved = mouse.position.x != lastMouse_.x;
	lastMouse_ = mouse.position;
	const bool outside = dragPosition_.y < -kRemoveMargin || dragPosition_.y > size().height + kRemoveMargin;
	if (part_ == Part::Stop && outside && removable(selected_)) {
		removeStop(*selected_);
		part_ = Part::None;
		report(onEdit);
		return;
	}
	if (moved) {
		moveDragged();
	}
}

void GradientEditor::mouseUp(const ViewMouse&)
{
	part_ = Part::None;
	if (std::exchange(pressed_, false) && gradient_ != atPress_) {
		report(onCommit);
	}
}

bool GradientEditor::keyDown(int keySymbol, OverlayModifiers)
{
	if (!overlayIsDeleteKey(keySymbol) || !removable(selected_)) {
		return false;
	}
	part_ = Part::None;
	pressed_ = false;
	removeStop(*selected_);
	report(onCommit);
	return true;
}

std::vector<ViewMenuItem> GradientEditor::menu(const Point2D& position)
{
	std::vector<ViewMenuItem> rows;
	if (const std::optional<std::size_t> hit = stopAt(position)) {
		const GradientStop target = gradient_.stops()[*hit];
		rows.push_back({"Delete Stop", removable(hit), [this, target] {
			// The gradient may have changed while the menu was open.
			const std::vector<GradientStop>& stops = gradient_.stops();
			const auto found = std::find(stops.begin(), stops.end(), target);
			const auto index = static_cast<std::size_t>(found - stops.begin());
			if (removable(index)) {
				removeStop(index);
				report(onCommit);
			}
		}});
		rows.push_back({});
	}
	const bool several = gradient_.stops().size() > 1;
	rows.push_back({"Distribute Stops Evenly", several, [this] {
		std::vector<GradientStop> stops = gradient_.stops();
		for (std::size_t i = 0; stops.size() > 1 && i < stops.size(); ++i) {
			stops[i].location = static_cast<double>(i) / static_cast<double>(stops.size() - 1);
		}
		commit(std::move(stops));
	}});
	rows.push_back({"Reverse Gradient", true, [this] {
		const std::vector<GradientStop>& stops = gradient_.stops();
		std::vector<GradientStop> reversed;
		for (std::size_t i = stops.size(); i-- > 0;) {
			// A midpoint belongs to the stop on its left, which is the other one once reversed.
			reversed.push_back({1 - stops[i].location, stops[i].color, i > 0 ? 1 - stops[i - 1].midpoint : 0.5});
		}
		selected_.reset();
		commit(std::move(reversed));
	}});
	rows.push_back({"Reset Gradient", true, [this] {
		selected_.reset();
		commit(GradientData::blackToWhite().stops());
	}});
	return rows;
}

// ---- Drawing ------------------------------------------------------------------------------------

void GradientEditor::draw(DrawKit& kit)
{
	kit.setStipple(OverlayStipple::Solid);
	kit.setLineWidth(1);
	kit.setColor(gray(0.16f));
	kit.rectangle({0, 0}, {size().width, size().height});
	const RectD ramp = rampBounds();
	drawChecker(kit, ramp);
	const int bands = std::clamp(static_cast<int>(ramp.x2 - ramp.x1), 1, 512);
	drawRamp(kit, ramp, bands, [this](double at) { return gradient_.colorAt(at); });
	kit.setColor(gray(1.0f, 0.25f));
	outline(kit, ramp);
	drawStops(kit);
	if (showsSliders()) {
		drawSliders(kit);
	}
}

void GradientEditor::drawStops(DrawKit& kit) const
{
	const std::vector<GradientStop>& stops = gradient_.stops();
	for (std::size_t i = 0; i + 1 < stops.size(); ++i) {
		const Point2D at = midpointPosition(i);
		kit.setColor(gray(0.7f));
		kit.polygon({{at.x - kDiamondHalf, at.y}, {at.x, at.y - kDiamondHalf}, {at.x + kDiamondHalf, at.y}, {at.x, at.y + kDiamondHalf}});
	}
	const auto drawStop = [&](std::size_t i) {
		const Point2D at = stopPosition(i);
		const double top = rampBounds().y1;
		OverlayColor color = shown(stops[i].color);
		color.a = 1;
		const RectD box{at.x - kHandleHalf, at.y - kHandleHalf, at.x + kHandleHalf, at.y + kHandleHalf};
		const OverlayColor edge = selected_ == i ? kit.standardColor(OverlayColorRole::Active) : gray(1.0f);
		kit.setColor(edge);
		kit.polygon({{box.x1, box.y2}, {box.x2, box.y2}, {at.x, top}});
		kit.setColor(color);
		kit.rectangle({box.x1, box.y1}, {box.x2, box.y2});
		kit.setColor(edge);
		outline(kit, box);
	};
	for (std::size_t i = 0; i < stops.size(); ++i) {
		if (selected_ != i) {
			drawStop(i);
		}
	}
	if (selected_) {
		drawStop(*selected_);
	}
}

void GradientEditor::drawSliders(DrawKit& kit) const
{
	static constexpr std::array<const char*, kComponents> labels{"R", "G", "B", "A"};
	const bool active = selected_.has_value();
	const RGBA color = active ? gradient_.stops()[*selected_].color : RGBA{0, 0, 0, 1};
	for (std::size_t i = 0; i < kComponents; ++i) {
		const RectD track = sliderBounds(i);
		const double middle = (track.y1 + track.y2) / 2;
		kit.setColor(gray(1.0f, active ? 0.9f : 0.3f));
		leftCenteredText(kit, labels[i], {kInset, middle});
		if (!active) {
			kit.setColor(gray(1.0f, 0.12f));
			kit.rectangle({track.x1, track.y1}, {track.x2, track.y2});
			continue;
		}
		if (i == kComponents - 1) {
			drawChecker(kit, track);
		}
		RGBA base = color;
		if (i != kComponents - 1) {
			base.a = 1;
		}
		drawRamp(kit, track, 32, [&](double at) { return withComponent(base, i, at); });
		const double value = component(color, i);
		const double x = track.x1 + std::clamp(value, 0.0, 1.0) * (track.x2 - track.x1);
		kit.setColor(gray(1.0f));
		kit.rectangle({x - 1.5, track.y1 - 3}, {x + 1.5, track.y2 + 3});
		std::array<char, 32> text{};
		std::snprintf(text.data(), text.size(), "%.2f", value);
		leftCenteredText(kit, text.data(), {track.x2 + 6, middle});
	}
}

OFXGRIP_NAMESPACE_END
