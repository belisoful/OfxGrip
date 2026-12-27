// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FlatType.hpp
	@brief The author's own value types behind one interface: make, copy, compare, encode, decode.

	Introduced in OfxGrip 0.5.0. A host stores an author's type as bytes it may move, copy, and save. A
	`FlatType` describes such a type to code that does not know it. The flat form states the type's
	version and a checksum, so damaged or newer bytes give an error and never a wrong value.
*/
#pragma once

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <concepts>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! What an author's type supplies to be stored as bytes.

	@discussion `decode` receives the version the bytes were written with, so it can read an older
	form. It returns false for bytes it cannot read. `kVersion` rises when the encoded form changes. */
template <typename T>
concept FlatValue = std::default_initializable<T> && std::copy_constructible<T> && std::equality_comparable<T> &&
	requires(const T& value, T& out, ByteWriter& writer, ByteReader& reader, std::uint16_t version) {
		{ T::kVersion } -> std::convertible_to<std::uint16_t>;
		{ value.encode(writer) } -> std::same_as<void>;
		{ T::decode(reader, version, out) } -> std::same_as<bool>;
	};

/*! Identifies a C++ type within one binary. */
using TypeKey = const void*;

namespace detail {
// Not constant: a Windows linker may give equal constants one address.
template <typename T>
inline char kTypeKey = 0;
}  // namespace detail

/*! The key of a type. */
template <typename T>
constexpr TypeKey typeKey() noexcept
{
	return &detail::kTypeKey<T>;
}

/*! A type known by its operations. The value pointers refer to objects of that type. */
class FlatType {
public:
	virtual ~FlatType() = default;
	virtual TypeKey key() const noexcept = 0;
	virtual std::uint16_t version() const noexcept = 0;
	virtual std::shared_ptr<void> make() const = 0;
	virtual std::shared_ptr<void> copy(const void* value) const = 0;
	virtual bool equal(const void* a, const void* b) const = 0;

	/*! The flat form of a value. */
	Bytes flatten(const void* value) const;
	/*! Reads a flat form. `storedVersion` receives the version it was written with, also when that
	    version is newer than this type and the result is an error. */
	Result<std::shared_ptr<void>> unflatten(std::span<const std::uint8_t> bytes, std::uint16_t* storedVersion = nullptr) const;

protected:
	virtual void encode(const void* value, ByteWriter& writer) const = 0;
	virtual bool decode(ByteReader& reader, std::uint16_t version, void* out) const = 0;
};

/*! The `FlatType` of an author's type. `Base` is `FlatType` or a class derived from it. */
template <FlatValue T, typename Base = FlatType>
class FlatTypeOf : public Base {
public:
	TypeKey key() const noexcept override { return typeKey<T>(); }
	std::uint16_t version() const noexcept override { return T::kVersion; }
	std::shared_ptr<void> make() const override { return std::make_shared<T>(); }
	std::shared_ptr<void> copy(const void* value) const override { return std::make_shared<T>(cast(value)); }
	bool equal(const void* a, const void* b) const override { return cast(a) == cast(b); }

protected:
	static const T& cast(const void* value) { return *static_cast<const T*>(value); }
	void encode(const void* value, ByteWriter& writer) const override { cast(value).encode(writer); }
	bool decode(ByteReader& reader, std::uint16_t version, void* out) const override { return T::decode(reader, version, *static_cast<T*>(out)); }
};

OFXGRIP_NAMESPACE_END
