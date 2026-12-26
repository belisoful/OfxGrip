// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/HistogramEditor.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

// In points.
constexpr double kInset = 10;
constexpr double kChannelRow = 18;
constexpr double kGap = 6;
constexpr double kMarkerStrip = 14;
constexpr double kOutputRamp = 10;
constexpr double kMarkerHalf = 5;
constexpr double kHitRadius = 8;
constexpr double kSlowDragScale = 0.1;

constexpr std::array<HistogramLevel, 5> kLevels{HistogramLevel::BlackIn, HistogramLevel::Gamma, HistogramLevel::WhiteIn, HistogramLevel::BlackOut, HistogramLevel::WhiteOut};

OverlayColor gray(float value, float alpha = 1.0f)
{
	return {value, value, value, alpha};
}

OverlayColor channelColor(HistogramChannel channel, float alpha = 1.0f)
{
	switch (channel) {
	case HistogramChannel::Red: return {1.0f, 0.35f, 0.3f, alpha};
	case HistogramChannel::Green: return {0.35f, 0.9f, 0.4f, alpha};
	case HistogramChannel::Blue: return {0.4f, 0.6f, 1.0f, alpha};
	case HistogramChannel::RGB:
	case HistogramChannel::Alpha: break;
	}
	return gray(0.85f, alpha);
}

const char* channelName(HistogramChannel channel)
{
	switch (channel) {
	case HistogramChannel::RGB: return "RGB";
	case HistogramChannel::Red: return "R";
	case HistogramChannel::Green: return "G";
	case HistogramChannel::Blue: return "B";
	case HistogramChannel::Alpha: return "A";
	}
	return "";
}

const char* levelName(HistogramLevel level)
{
	switch (level) {
	case HistogramLevel::BlackIn: return "Black In";
	case HistogramLevel::Gamma: return "Gamma";
	case HistogramLevel::WhiteIn: return "White In";
	case HistogramLevel::BlackOut: return "Black Out";
	case HistogramLevel::WhiteOut: return "White Out";
	}
	return "";
}

double& valueOf(ChannelLevels& levels, HistogramLevel level)
{
	switch (level) {
	case HistogramLevel::BlackIn: return levels.blackIn;
	case HistogramLevel::Gamma: return levels.gamma;
	case HistogramLevel::WhiteIn: return levels.whiteIn;
	case HistogramLevel::BlackOut: return levels.blackOut;
	case HistogramLevel::WhiteOut: break;
	}
	return levels.whiteOut;
}

bool isOutput(HistogramLevel level)
{
	return level == HistogramLevel::BlackOut || level == HistogramLevel::WhiteOut;
}

bool within(const RectD& r, const Point2D& p)
{
	return p.x >= r.x1 && p.x <= r.x2 && p.y >= r.y1 && p.y <= r.y2;
}

HistogramChannel channelAt(std::size_t index)
{
	return static_cast<HistogramChannel>(index);
}

}  // namespace

void HistogramEditor::setLevels(const HistogramLevels& levels)
{
	if (levels != levels_) {
		levels_ = levels;
		redraw();
	}
}

void HistogramEditor::setChannel(HistogramChannel channel)
{
	if (channel != channel_) {
		channel_ = channel;
		dragging_ = false;
		redraw();
	}
}

void HistogramEditor::setDistribution(HistogramChannel channel, std::vector<float> bars)
{
	bars_[static_cast<std::size_t>(channel)] = std::move(bars);
	if (channel == channel_) {
		redraw();
	}
}

void HistogramEditor::report(const std::function<void(const HistogramLevels&)>& handler) const
{
	if (handler) {
		// The handler may replace itself or set the levels.
		const std::function<void(const HistogramLevels&)> call = handler;
		const HistogramLevels levels = levels_;
		call(levels);
	}
}

void HistogramEditor::commit(const HistogramLevels& levels)
{
	if (levels != levels_) {
		levels_ = levels;
		redraw();
		report(onCommit);
	}
}

// ---- Geometry -----------------------------------------------------------------------------------

RectD HistogramEditor::outputBounds() const noexcept
{
	const double bottom = kInset + kMarkerStrip;
	return {kInset, bottom, std::max(kInset, size().width - kInset), bottom + kOutputRamp};
}

RectD HistogramEditor::graphBounds() const noexcept
{
	const RectD output = outputBounds();
	const double bottom = output.y2 + kGap + kMarkerStrip;
	return {output.x1, bottom, output.x2, std::max(bottom, size().height - kInset - kChannelRow - kGap)};
}

RectD HistogramEditor::channelBounds(HistogramChannel channel) const noexcept
{
	const RectD graph = graphBounds();
	const double width = (graph.x2 - graph.x1) / static_cast<double>(HistogramLevels::kChannelCount);
	const double left = graph.x1 + width * static_cast<double>(channel);
	return {left, graph.y2 + kGap, left + width, graph.y2 + kGap + kChannelRow};
}

double HistogramEditor::fraction(HistogramLevel level) const noexcept
{
	const ChannelLevels& c = levels_.channel(channel_);
	switch (level) {
	case HistogramLevel::BlackIn: return c.blackIn;
	case HistogramLevel::WhiteIn: return c.whiteIn;
	case HistogramLevel::BlackOut: return c.blackOut;
	case HistogramLevel::WhiteOut: return c.whiteOut;
	case HistogramLevel::Gamma: break;
	}
	// `apply` raises the input to 1 / gamma, so the input that gives one half is 0.5 to the gamma.
	const double gamma = c.gamma > 0 && std::isfinite(c.gamma) ? c.gamma : 1.0;
	return c.blackIn + std::pow(0.5, gamma) * (c.whiteIn - c.blackIn);
}

void HistogramEditor::setFraction(HistogramLevel level, double value) noexcept
{
	ChannelLevels& c = levels_.channel(channel_);
	const double held = std::clamp(value, 0.0, 1.0);
	switch (level) {
	case HistogramLevel::BlackIn: c.blackIn = std::min(held, c.whiteIn - kMinInputRange); return;
	case HistogramLevel::WhiteIn: c.whiteIn = std::max(held, c.blackIn + kMinInputRange); return;
	case HistogramLevel::BlackOut: c.blackOut = held; return;
	case HistogramLevel::WhiteOut: c.whiteOut = held; return;
	case HistogramLevel::Gamma: break;
	}
	const double range = c.whiteIn - c.blackIn;
	if (range == 0) {
		return;
	}
	const double t = std::clamp((value - c.blackIn) / range, std::pow(0.5, kMaxGamma), std::pow(0.5, kMinGamma));
	c.gamma = std::clamp(std::log(t) / std::log(0.5), kMinGamma, kMaxGamma);
}

Point2D HistogramEditor::markerPosition(HistogramLevel level) const noexcept
{
	const RectD r = isOutput(level) ? outputBounds() : graphBounds();
	// A level outside 0 to 1 shows its marker at the edge.
	return {r.x1 + std::clamp(fraction(level), 0.0, 1.0) * (r.x2 - r.x1), r.y1 - kMarkerStrip / 2};
}

bool HistogramEditor::markerAt(const Point2D& position, HistogramLevel& out) const noexcept
{
	double nearest = kHitRadius;
	bool found = false;
	for (const HistogramLevel level : kLevels) {
		const Point2D at = markerPosition(level);
		const double distance = std::abs(at.x - position.x);
		if (std::abs(at.y - position.y) <= kMarkerStrip / 2 && distance <= nearest && (!found || distance < nearest)) {
			nearest = distance;
			out = level;
			found = true;
		}
	}
	return found;
}

// ---- Editing ------------------------------------------------------------------------------------

void HistogramEditor::mouseDown(const ViewMouse& mouse)
{
	if (mouse.modifiers.isContextMenu(macConvention)) {
		return;
	}
	dragging_ = false;
	for (std::size_t i = 0; i < HistogramLevels::kChannelCount; ++i) {
		if (within(channelBounds(channelAt(i)), mouse.position)) {
			setChannel(channelAt(i));
			return;
		}
	}
	HistogramLevel level{};
	if (!markerAt(mouse.position, level)) {
		return;
	}
	active_ = level;
	redraw();
	if (mouse.clicks == 2) {
		HistogramLevels next = levels_;
		ChannelLevels defaults;
		valueOf(next.channel(channel_), level) = valueOf(defaults, level);
		commit(next);
		return;
	}
	dragging_ = true;
	atPress_ = levels_;
	dragX_ = markerPosition(level).x;
	lastX_ = mouse.position.x;
}

void HistogramEditor::mouseDragged(const ViewMouse& mouse)
{
	if (!dragging_ || mouse.position.x == lastX_) {
		return;
	}
	// The scaled steps add up, so pressing or releasing Alt during a drag never makes the marker jump.
	dragX_ += (mouse.position.x - lastX_) * (mouse.modifiers.isFineDrag() ? kSlowDragScale : 1.0);
	lastX_ = mouse.position.x;
	const RectD r = isOutput(active_) ? outputBounds() : graphBounds();
	if (r.x2 <= r.x1) {
		return;
	}
	const HistogramLevels before = levels_;
	setFraction(active_, (dragX_ - r.x1) / (r.x2 - r.x1));
	if (levels_ != before) {
		redraw();
		report(onEdit);
	}
}

void HistogramEditor::mouseUp(const ViewMouse&)
{
	if (std::exchange(dragging_, false) && levels_ != atPress_) {
		report(onCommit);
	}
}

std::vector<ViewMenuItem> HistogramEditor::menu(const Point2D&)
{
	const HistogramChannel channel = channel_;
	return {
		{std::string("Reset ") + channelName(channel), levels_.channel(channel) != ChannelLevels{}, [this, channel] {
			HistogramLevels next = levels_;
			next.channel(channel) = ChannelLevels{};
			commit(next);
		}},
		{"Reset All Channels", levels_ != HistogramLevels{}, [this] { commit(HistogramLevels{}); }},
	};
}

// ---- Drawing ------------------------------------------------------------------------------------

std::string HistogramEditor::readout() const
{
	ChannelLevels levels = levels_.channel(channel_);
	std::array<char, 48> text{};
	std::snprintf(text.data(), text.size(), "%s %.2f", levelName(active_), valueOf(levels, active_));
	return text.data();
}

void HistogramEditor::draw(DrawKit& kit)
{
	kit.setStipple(OverlayStipple::Solid);
	kit.setLineWidth(1);
	kit.setColor(gray(0.16f));
	kit.rectangle({0, 0}, {size().width, size().height});

	for (std::size_t i = 0; i < HistogramLevels::kChannelCount; ++i) {
		const HistogramChannel channel = channelAt(i);
		const RectD r = channelBounds(channel);
		kit.setColor(gray(channel == channel_ ? 0.36f : 0.24f));
		kit.rectangle({r.x1 + 1, r.y1}, {r.x2 - 1, r.y2});
		kit.setColor(channelColor(channel, channel == channel_ ? 1.0f : 0.6f));
		kit.text(channelName(channel), {(r.x1 + r.x2) / 2, (r.y1 + r.y2) / 2}, OverlayTextAlign::Center);
	}

	const RectD graph = graphBounds();
	const double width = graph.x2 - graph.x1;
	const double height = graph.y2 - graph.y1;
	kit.setColor(gray(0.1f));
	kit.rectangle({graph.x1, graph.y1}, {graph.x2, graph.y2});
	const std::vector<float>& bars = bars_[static_cast<std::size_t>(channel_)];
	float tallest = 0;
	for (const float bar : bars) {
		tallest = std::isfinite(bar) ? std::max(tallest, bar) : tallest;
	}
	kit.setColor(channelColor(channel_, 0.45f));
	for (std::size_t i = 0; tallest > 0 && i < bars.size(); ++i) {
		if (std::isfinite(bars[i]) && bars[i] > 0) {
			const auto at = [&](std::size_t bar) { return graph.x1 + width * static_cast<double>(bar) / static_cast<double>(bars.size()); };
			kit.rectangle({at(i), graph.y1}, {at(i + 1), graph.y1 + height * static_cast<double>(bars[i] / tallest)});
		}
	}

	const ChannelLevels& levels = levels_.channel(channel_);
	const auto steps = static_cast<std::size_t>(std::clamp(width, 2.0, 1024.0));
	std::vector<Point2D> line(steps);
	for (std::size_t i = 0; i < steps; ++i) {
		const double x = static_cast<double>(i) / static_cast<double>(steps - 1);
		line[i] = {graph.x1 + x * width, graph.y1 + std::clamp(levels.apply(x), 0.0, 1.0) * height};
	}
	kit.setColor(channelColor(channel_));
	kit.lineStrip(line);

	const RectD output = outputBounds();
	constexpr int bands = 64;
	for (int band = 0; band < bands; ++band) {
		const auto tone = static_cast<float>(band) / (bands - 1);
		const OverlayColor full = channelColor(channel_);
		const bool colored = channel_ != HistogramChannel::RGB && channel_ != HistogramChannel::Alpha;
		kit.setColor(colored ? OverlayColor{full.r * tone, full.g * tone, full.b * tone, 1.0f} : gray(tone));
		kit.rectangle({output.x1 + width * band / bands, output.y1}, {output.x1 + width * (band + 1) / bands, output.y2});
	}

	for (const HistogramLevel level : kLevels) {
		const Point2D at = markerPosition(level);
		const bool black = level == HistogramLevel::BlackIn || level == HistogramLevel::BlackOut;
		const std::vector<Point2D> triangle{{at.x - kMarkerHalf, at.y - kMarkerHalf}, {at.x + kMarkerHalf, at.y - kMarkerHalf}, {at.x, at.y + kMarkerHalf}};
		kit.setColor(gray(black ? 0.0f : level == HistogramLevel::Gamma ? 0.5f : 1.0f));
		kit.polygon(triangle);
		kit.setColor(level == active_ ? kit.standardColor(OverlayColorRole::Active) : gray(0.75f));
		kit.lineLoop(triangle);
	}

	kit.setColor(gray(1.0f, 0.9f));
	kit.text(readout(), {graph.x1 + 6, graph.y2 - 4}, OverlayTextAlign::LeftTop);
}

OFXGRIP_NAMESPACE_END
