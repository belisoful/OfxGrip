// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ArbitraryType.hpp
	@brief The operations of an arbitrary parameter's value type, which the adapter runs on the text a host stores.

	Introduced in OfxGrip 0.5.0. An author's type is a `FlatValue`. It may add any of these:

	- `static T interpolate(const T& a, const T& b, double t)`. Without it the parameter holds each
	  keyframe's value until the next one.
	- `bool operator<(const T&) const`. Without it two unequal values have no order.
	- `std::string toText() const` with `static bool fromText(std::string_view, T&)`, for copy and
	  paste as text.
	- `static constexpr bool kPlainText = true` beside those two, for a type whose text is all of it. The
	  parameter is then the host's own text field, as `TextValue` is.

	Every operation runs on any thread and must not change shared state.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Namespace.hpp>
#include <ofxgrip/core/FlatType.hpp>

#include <compare>
#include <concepts>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! An arbitrary value type known by its operations. */
class ArbitraryType : public FlatType {
public:
	virtual bool interpolates() const noexcept = 0;
	/*! The value at `t` from `a` (0) to `b` (1). A type that does not interpolate gives a copy of `a`
	    below 1. */
	virtual std::shared_ptr<void> interpolate(const void* a, const void* b, double t) const = 0;
	/*! `unordered` for unequal values of a type without an order. */
	virtual std::partial_ordering compare(const void* a, const void* b) const = 0;
	/*! Nothing when the type has no text form. */
	virtual std::optional<std::string> toText(const void* value) const = 0;
	/*! Null when the type has no text form or does not accept the text. */
	virtual std::shared_ptr<void> fromText(std::string_view text) const = 0;
	/*! Whether the text form is the whole value, and the user types it. */
	virtual bool isPlainText() const noexcept { return false; }
};

/*! The `ArbitraryType` of an author's type. */
template <FlatValue T>
class ArbitraryTypeOf final : public FlatTypeOf<T, ArbitraryType> {
	using Base = FlatTypeOf<T, ArbitraryType>;
	static constexpr bool kInterpolates = requires(const T& a, double t) {
		{ T::interpolate(a, a, t) } -> std::convertible_to<T>;
	};
	static constexpr bool kOrdered = requires(const T& a) {
		{ a < a } -> std::convertible_to<bool>;
	};
	static constexpr bool kText = requires(const T& a, T& out, std::string_view text) {
		{ a.toText() } -> std::convertible_to<std::string>;
		{ T::fromText(text, out) } -> std::same_as<bool>;
	};

public:
	ArbitraryTypeOf() = default;
	/*! A type whose new values start as `initial`. */
	explicit ArbitraryTypeOf(T initial) : initial_(std::move(initial)) {}

	std::shared_ptr<void> make() const override { return std::make_shared<T>(initial_); }
	bool interpolates() const noexcept override { return kInterpolates; }
	std::shared_ptr<void> interpolate(const void* a, const void* b, double t) const override
	{
		if constexpr (kInterpolates) {
			return std::make_shared<T>(T::interpolate(Base::cast(a), Base::cast(b), t));
		} else {
			return this->copy(t < 1.0 ? a : b);
		}
	}
	std::partial_ordering compare(const void* a, const void* b) const override
	{
		if (this->equal(a, b)) {
			return std::partial_ordering::equivalent;
		}
		if constexpr (kOrdered) {
			return Base::cast(a) < Base::cast(b) ? std::partial_ordering::less : std::partial_ordering::greater;
		} else {
			return std::partial_ordering::unordered;
		}
	}
	std::optional<std::string> toText(const void* value) const override
	{
		if constexpr (kText) {
			return Base::cast(value).toText();
		} else {
			(void)value;
			return std::nullopt;
		}
	}
	std::shared_ptr<void> fromText(std::string_view text) const override
	{
		if constexpr (kText) {
			auto out = std::make_shared<T>();
			return T::fromText(text, *out) ? std::shared_ptr<void>(out) : nullptr;
		} else {
			(void)text;
			return nullptr;
		}
	}

	bool isPlainText() const noexcept override
	{
		if constexpr (kText && requires { T::kPlainText; }) {
			return T::kPlainText;
		} else {
			return false;
		}
	}

private:
	T initial_{};
};

OFXGRIP_AEGRIP_NAMESPACE_END
