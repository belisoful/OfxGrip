// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InstanceValue.hpp
	@brief One value of a type that an instance keeps in the project, beside its parameters.

	Introduced in OfxGrip 0.5.0. `HostInstance::state()` keeps bytes under a key. This class puts a type on
	them. The type has `void write(ByteWriter&) const` and `bool read(ByteReader&)`, and a default.

	@code
	struct Counter {
	    std::uint32_t count{0};
	    void write(ofxgrip::ByteWriter& out) const { out.u32(count); }
	    bool read(ofxgrip::ByteReader& in) { return in.u32(count); }
	};
	const ofxgrip::InstanceValue<Counter> changes_{"changes"};
	@endcode

	Undo does not reach the value, because it is no parameter.
*/
#pragma once

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/ofx/effect/HostInstance.hpp>

#include <string>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

template <typename T>
class InstanceValue {
public:
	/*! A project keeps the value under `key`, so the key does not change between versions. */
	explicit InstanceValue(std::string key) : key_(std::move(key)) {}

	/*! The value, or the default where the project has none or one that does not read. */
	T get(HostInstance& host) const
	{
		Bytes bytes;
		T value{};
		if (host.state().load(key_, bytes)) {
			return T{};
		}
		ByteReader reader(bytes);
		return value.read(reader) ? value : T{};
	}
	/*! Keeps a value. Call it where the host allows a parameter write. */
	Error set(HostInstance& host, const T& value) const
	{
		Bytes bytes;
		ByteWriter writer(bytes);
		value.write(writer);
		return host.state().store(key_, bytes);
	}

private:
	std::string key_;
};

OFXGRIP_NAMESPACE_END
