// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*! Runs a render that computes on premultiplied color inside an effect whose frames hold straight color. */
#pragma once

#include <ofxgrip/adapters/aegrip/RenderFrame.hpp>

#include <functional>
#include <optional>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! An image for premultiplied color with the size and the place of `like`, on its device. */
Error makePremultipliedImage(KernelImage like, KernelImage& out);
/*! A premultiplied copy of an image with straight color. An image without pixels stays one. */
Error premultipliedImage(const RenderFrame& frame, const KernelImage& straight, KernelImage& out);
/*! Writes premultiplied color as straight color into the frame's area. */
Error writePremultiplied(const RenderFrame& frame, const KernelImage& image);

/*! Hands `work` the native frame with other images, and writes what it draws into the frame's area.
    @discussion The output is transparent at first. The one input is the layer, or there is none. Both
    hold premultiplied color, in 32-bit float where OfxGrip makes such an image on the frame's device. An
    output over `bounds` needs a CPU frame. Empty bounds are the output's own. */
Error renderPremultiplied(const RenderFrame& frame, std::optional<LayerRequest> source, const RectI& bounds, const std::function<Error(ofxgrip::RenderFrame& native)>& work);

OFXGRIP_AEGRIP_NAMESPACE_END
