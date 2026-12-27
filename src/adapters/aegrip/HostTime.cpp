// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/HostTime.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();

/*! `a * b`, or nothing when the product does not fit. `b` is positive. */
std::optional<std::int64_t> multiply(std::int64_t a, std::int64_t b) noexcept
{
	if (a > kMax / b || a < kMin / b) {
		return std::nullopt;
	}
	return a * b;
}

struct Divided {
	std::int64_t quotient;
	std::int64_t remainder;  /*!< From 0 to below the divisor. */
};

/*! Division that rounds down, for a positive divisor. */
Divided divide(std::int64_t a, std::int64_t b) noexcept
{
	Divided out{a / b, a % b};
	if (out.remainder < 0) {
		out.remainder += b;
		--out.quotient;
	}
	return out;
}

/*! Compares `an / ad` with `bn / bd` by their continued fractions, which needs no wider integer. */
std::strong_ordering compare(std::int64_t an, std::int64_t ad, std::int64_t bn, std::int64_t bd) noexcept
{
	bool swapped = false;
	for (;;) {
		const Divided a = divide(an, ad);
		const Divided b = divide(bn, bd);
		std::strong_ordering order = a.quotient <=> b.quotient;
		if (order == std::strong_ordering::equal) {
			if (a.remainder != 0 && b.remainder != 0) {
				// Both fractions lie in (0, 1). Their reciprocals compare the other way round.
				an = ad;
				ad = a.remainder;
				bn = bd;
				bd = b.remainder;
				swapped = !swapped;
				continue;
			}
			order = (a.remainder != 0) <=> (b.remainder != 0);
		}
		return swapped ? 0 <=> order : order;
	}
}

}  // namespace

Rational exactFrameRate(double framesPerSecond) noexcept
{
	if (!(framesPerSecond > 0) || framesPerSecond > 1.0e6) {
		return {0, 1};
	}
	const double whole = std::round(framesPerSecond);
	if (whole > 0 && std::abs(framesPerSecond - whole) < 1e-6) {
		return {static_cast<std::int64_t>(whole), 1};
	}
	// Video runs at 1000/1001 of a whole rate. A host states two or three decimals of it.
	const double video = std::round(framesPerSecond * 1.001);
	if (video > 0 && std::abs(framesPerSecond - video / 1.001) < 6e-3) {
		return {static_cast<std::int64_t>(video) * 1000, 1001};
	}
	return {std::max<std::int64_t>(1, std::llround(framesPerSecond * 1000)), 1000};
}

std::strong_ordering operator<=>(const HostTime& a, const HostTime& b) noexcept
{
	return compare(a.value_, a.scale_, b.value_, b.scale_);
}

std::optional<HostTime> HostTime::ofFrame(std::int64_t frame, Rational rate) noexcept
{
	if (rate.num <= 0 || rate.den <= 0) {
		return std::nullopt;
	}
	const std::optional<std::int64_t> value = multiply(frame, rate.den);
	if (!value) {
		return std::nullopt;
	}
	return HostTime(*value, rate.num);
}

HostTime HostTime::ofFrames(Time frames, Rational rate) noexcept
{
	if (rate.num <= 0 || rate.den <= 0 || !std::isfinite(frames)) {
		return {};
	}
	// A whole frame is exact. A fraction keeps 1/65536 of a frame.
	constexpr double kParts = 65536;
	const double whole = std::round(frames);
	if (std::abs(frames - whole) < 0.5 / kParts) {
		return ofFrame(static_cast<std::int64_t>(std::clamp(whole, -9.0e15, 9.0e15)), rate).value_or(HostTime{});
	}
	const auto parts = static_cast<std::int64_t>(std::llround(std::clamp(frames, -1.0e9, 1.0e9) * kParts));
	return HostTime(parts * rate.den, rate.num * static_cast<std::int64_t>(kParts));
}

std::int64_t HostTime::frameIndex(Rational rate) const noexcept
{
	if (rate.num <= 0 || rate.den <= 0) {
		return 0;
	}
	// The estimate is off by one frame at most below 2^50 frames. The exact comparison settles it. The
	// loops are bounded for a time beyond that.
	auto frame = static_cast<std::int64_t>(std::clamp(frames(rate), -9.0e18, 9.0e18));
	for (int i = 0; i < 4; ++i) {
		const std::optional<HostTime> start = ofFrame(frame, rate);
		if (!start || *start <= *this) {
			break;
		}
		--frame;
	}
	for (int i = 0; i < 4; ++i) {
		const std::optional<HostTime> next = ofFrame(frame + 1, rate);
		if (!next || *next > *this) {
			break;
		}
		++frame;
	}
	return frame;
}

Time HostTime::frames(Rational rate) const noexcept
{
	return rate.num <= 0 || rate.den <= 0 ? 0.0 : seconds() * rate.value();
}

std::optional<HostTime> HostTime::atScale(std::int64_t scale) const noexcept
{
	if (scale <= 0) {
		return std::nullopt;
	}
	// The magnitude is unsigned, because that of the smallest value has no signed form.
	const std::uint64_t magnitude = value_ < 0 ? 0 - static_cast<std::uint64_t>(value_) : static_cast<std::uint64_t>(value_);
	const auto common = static_cast<std::int64_t>(std::gcd(magnitude, static_cast<std::uint64_t>(scale_)));
	const std::int64_t value = value_ / common;
	const std::int64_t reduced = scale_ / common;
	if (scale % reduced != 0) {
		return std::nullopt;
	}
	const std::optional<std::int64_t> scaled = multiply(value, scale / reduced);
	if (!scaled) {
		return std::nullopt;
	}
	return HostTime(*scaled, scale);
}

OFXGRIP_AEGRIP_NAMESPACE_END
