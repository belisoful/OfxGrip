// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  RenderSnapshot.hpp
	@brief The immutable, time-correct snapshot every render reads, and its versioned codec.

	Introduced in OfxGrip 0.1.0. The snapshot implements D-002: it holds every state parameter's
	value at the render time, the host's render information, extension blobs, and the license
	state. The OFX adapter builds one at render start from timed reads; FxGrip builds the same
	shape in `pluginState`. Render reads only this object (D-003). The codec is a little-endian
	tag-length-value stream with a version header, identical on every platform, so a snapshot can
	be cached, logged, compared, and carried across a process boundary.
*/
#pragma once

#include <ofxgrip/core/ColorGamut.hpp>
#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! What the host told the render. Render scale and field come from the action arguments, never
    from an image (Q-OFX-ANY-016). */
struct RenderInfo {
	Time time{0};
	double frameRate{24.0};
	Point2D renderScale{1, 1};
	Field field{Field::None};
	bool draft{false};
	bool interactive{false};
	bool sequential{false};
	RectI renderWindow;                /*!< The pixel window this render covers. */
	Point2D projectSize{0, 0};
	Point2D projectOffset{0, 0};
	double pixelAspect{1.0};
	/*! The OpenFX native name of the colourspace the frames are in. Set for an effect that
	    declares colour management: the choice in its Color Space menu (`ColorSpaceMenu`, or the
	    adapter's menu), or the host's name for the output clip when the choice is Automatic.
	    Empty when neither names one. */
	std::string colourspace;
	std::string resolvePage;           /*!< `Edit`, `Color`, or `Fusion` on Resolve; else empty. */
	Time effectDuration{0};            /*!< The effect's duration in frames. Introduced in OfxGrip 0.5.0. */
	/*! The timing of each input clip of the context and of the output clip, in that order. Introduced in
	    OfxGrip 0.5.0. */
	std::vector<ClipTiming> clips;
	/*! How far a transition has run at `time`, from 0 (all of `SourceFrom`) to 1 (all of
	    `SourceTo`). The host controls it. Set in the Transition context only. Introduced in
	    OfxGrip 0.5.0. */
	std::optional<double> transition;
	/*! The time of the `Source` frame a retimer shows at `time`. A fractional time lies between
	    two frames. The host controls it. Set in the Retimer context only. Introduced in OfxGrip
	    0.5.0. */
	std::optional<Time> sourceTime;
	/*! The view, on a host with Nuke's extensions. Introduced in OfxGrip 0.5.0. */
	int view{0};

	/*! The timing of a clip by name, or null. Introduced in OfxGrip 0.5.0. */
	const ClipTiming* clip(std::string_view name) const noexcept
	{
		for (const ClipTiming& timing : clips) {
			if (timing.name == name) {
				return &timing;
			}
		}
		return nullptr;
	}
	bool operator==(const RenderInfo&) const = default;
};

/*! The license state render code gates on. */
enum class LicenseState : std::uint8_t {
	Unknown = 0,
	Licensed,
	Trial,
	Unlicensed,
};

/*! The snapshot. Immutable once built. */
class RenderSnapshot {
public:
	/*! The codec version this build writes. Version 2 adds the timing section. */
	static constexpr std::uint16_t kCodecVersion = 2;

	const Value* value(ParameterId id) const noexcept;
	bool has(ParameterId id) const noexcept { return value(id) != nullptr; }
	double number(ParameterId id, double fallback = 0.0) const noexcept;
	int integer(ParameterId id, int fallback = 0) const noexcept;
	bool boolean(ParameterId id, bool fallback = false) const noexcept;
	Point2D point(ParameterId id, Point2D fallback = {}) const noexcept;
	Point3D point3D(ParameterId id, Point3D fallback = {}) const noexcept;
	RGB rgb(ParameterId id, RGB fallback = {}) const noexcept;
	RGBA rgba(ParameterId id, RGBA fallback = {}) const noexcept;
	std::string string(ParameterId id, std::string fallback = {}) const;
	const std::map<ParameterId, Value>& values() const noexcept { return values_; }

	const RenderInfo& info() const noexcept { return info_; }
	/*! The gamut and transfer of the frames: `colorSpaceNamed` of the info's colourspace.
	    Nothing when the name is empty or names a space `ColorGamut` does not implement.
	    Introduced in OfxGrip 0.5.0. */
	std::optional<ColorSpace> colorSpace() const noexcept { return colorSpaceNamed(info_.colourspace); }
	LicenseState license() const noexcept { return license_; }
	/*! An extension's blob by key, or null. */
	const Bytes* extra(std::string_view key) const noexcept;
	const std::map<std::string, Bytes>& extras() const noexcept { return extras_; }

	/*! Encodes the snapshot. */
	Bytes encode() const;
	/*! Decodes a snapshot. A truncated, wrong-typed, or newer-version stream is an error, never
	    a read past the bytes. */
	static Error decode(std::span<const std::uint8_t> bytes, RenderSnapshot& out);
	bool operator==(const RenderSnapshot&) const = default;

private:
	friend class RenderSnapshotBuilder;
	std::map<ParameterId, Value> values_;
	std::map<std::string, Bytes> extras_;
	RenderInfo info_;
	LicenseState license_{LicenseState::Unknown};
};

/*! Builds a snapshot. The adapter fills the parameter values and the render information, posts
    `BuildSnapshot` so extensions add their blobs, then calls `build`. */
class RenderSnapshotBuilder {
public:
	RenderSnapshotBuilder& set(ParameterId id, Value value);
	RenderSnapshotBuilder& setExtra(std::string key, Bytes data);
	RenderSnapshotBuilder& setInfo(RenderInfo info);
	RenderSnapshotBuilder& setLicense(LicenseState state);
	const RenderInfo& info() const noexcept { return snapshot_.info_; }
	/*! What the snapshot holds so far. */
	const RenderSnapshot& snapshot() const noexcept { return snapshot_; }
	RenderSnapshot build() const { return snapshot_; }

private:
	RenderSnapshot snapshot_;
};

OFXGRIP_NAMESPACE_END
