// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Interact.hpp
	@brief The overlay of an `Effect`: its access to the parameters, and its hand-over to the
	       overlay interact.

	Introduced in OfxGrip 0.4.0. An effect that sets the manifest property `overlay` and returns a
	control from `Effect::createOverlay` gets an overlay. `OverlayInteract`
	(`effect/OverlayInteract.hpp`) runs it.
*/
#pragma once

#include <ofxgrip/core/Overlay.hpp>
#include <ofxgrip/ofx/Actions.hpp>
#include <ofxgrip/ofx/Effect.hpp>
#include <ofxgrip/ofx/Suites.hpp>
#include <ofxgrip/ofx/effect/OverlayInteract.hpp>

#include <memory>
#include <optional>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

/*! The parameter seam over an effect's service. A point parameter the host draws its own
    handle for (Q-NUKE-005) stands the part down. A path lives in a custom or string parameter
    as the base64 text of `PathData::encode`, or in a bytes parameter as the bytes; an empty
    value reads as an empty path. */
class EffectOverlayParameters final : public OverlayParameters {
public:
	explicit EffectOverlayParameters(Effect& effect) : effect_(effect) {}
	bool getPoint(ParameterId id, Time time, Point2D& out) override;
	bool setPoint(ParameterId id, Time time, const Point2D& value) override;
	bool getNumber(ParameterId id, Time time, double& out) override;
	bool setNumber(ParameterId id, Time time, double value) override;
	bool getPath(ParameterId id, Time time, PathData& out) override;
	bool setPath(ParameterId id, Time time, const PathData& value) override;
	bool hostDrawsHandle(ParameterId id) override;

private:
	bool write(ParameterId id, Time time, const Value& value);
	Effect& effect_;
};

/*! A manifest-based effect behind an overlay. Introduced in OfxGrip 0.5.0. */
class EffectOverlayOwner final : public OverlayOwner {
public:
	explicit EffectOverlayOwner(Effect& effect) : effect_(effect), parameters_(effect) {}
	HostInstance& host() override { return effect_.ofxServices().host(); }
	std::unique_ptr<OverlayControl> createOverlay() override { return effect_.createOverlay(parameters_); }
	void flush() override { effect_.flush(); }

private:
	Effect& effect_;
	EffectOverlayParameters parameters_;
};

OFXGRIP_NAMESPACE_END
