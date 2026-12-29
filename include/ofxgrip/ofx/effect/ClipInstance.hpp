// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ClipInstance.hpp
	@brief One clip of a native effect instance: what the host states about it.

	Introduced in OfxGrip 0.5.0. A render reads images from its `RenderFrame`. This class answers
	the questions of the other actions.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/ofx/api/Properties.hpp>
#include <ofxgrip/ofx/effect/HostInstance.hpp>
#include <ofxgrip/ofx/effect/InputImage.hpp>

#include <memory>
#include <optional>
#include <string>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

/*! A clip's CPU image outside a render. The view holds while a copy of the frame lives, and at most until
    the action ends. Introduced in OfxGrip 0.5.0. */
struct HostFrame {
	ImageView view;
	Time time{0};
	std::shared_ptr<const HostImage> owner;
};

/*! A view, made where it is used. */
class ClipInstance {
public:
	ClipInstance(HostInstance& host, std::string name) : host_(host), name_(std::move(name)), properties_(host.clipProperties(name_)) {}

	const std::string& name() const noexcept { return name_; }
	/*! Whether the context has the clip. Every other call answers its default when it does not. */
	bool exists() const noexcept { return raw() != nullptr; }
	OfxImageClipHandle raw() const noexcept { return host_.clipHandle(name_); }
	const Properties<ClipOwner>& properties() const noexcept { return properties_; }

	/*! Whether the host states an input. Resolve states one on every clip (Q-RESOLVE-002), so a
	    render decides by the image it got. */
	bool connected() const { return properties_.get(prop::clip::kConnected, false); }
	/*! The format the effect receives, after its clip preferences. */
	Components components() const;
	BitDepth depth() const;
	/*! The format before the clip preferences. */
	Components unmappedComponents() const;
	BitDepth unmappedDepth() const;
	double pixelAspect() const { return properties_.get(prop::clip::kPixelAspect, 1.0); }
	Premultiplication premultiplication() const;
	/*! The frames, the frame rate, and the field order. */
	ClipTiming timing() const { return host_.time().clipTiming(name_); }
	/*! In the effect's canonical coordinates (`HostInstance::canonicalScale`). Empty when the clip
	    has no image. That includes a clip the host states as not connected (Q-RESOLVE-054). On Resolve's
	    Fusion page the call does not return while a parameter change of a script that locked the
	    composition is handled (Q-RESOLVE-063). */
	std::optional<RectD> regionOfDefinition(Time time) const;
	/*! Reads one frame of the clip, for a measurement. Call it while a parameter change is handled. A
	    render uses `RenderFrame::inputAt`, and a pass over many frames the `Analysis` feature. The host
	    chooses the image's resolution. Introduced in OfxGrip 0.5.0. */
	Error image(Time time, HostFrame& out) const;

private:
	HostInstance& host_;
	std::string name_;
	Properties<ClipOwner> properties_;
};

OFXGRIP_NAMESPACE_END
