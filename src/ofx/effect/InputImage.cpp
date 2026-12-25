// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/InputImage.hpp>

#include "ofxImageEffect.h"

#include <cstdint>
#include <cstdlib>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

Components imageComponents(const ImageDesc& desc, int rowBytes) noexcept
{
	if (desc.components != Components::None) {
		return desc.components;
	}
	const std::size_t channel = bytesPerComponent(desc.depth);
	if (rowBytes == 0 || channel == 0 || desc.bounds.width() <= 0) {
		return Components::RGBA;
	}
	// A row can end in padding, so the number is rounded down to a layout that fits.
	const std::size_t channels = static_cast<std::size_t>(std::abs(rowBytes)) / static_cast<std::size_t>(desc.bounds.width()) / channel;
	return channels >= 4 ? Components::RGBA : channels == 3 ? Components::RGB : Components::Alpha;
}

bool readHostImage(const PropertySet& props, const RenderArgs& args, bool needsIntermediateCopy, ImageView& outView, GpuImage& outGpu)
{
	ImageDesc desc;
	const std::vector<int> bounds = props.getInts(kOfxImagePropBounds);
	const std::vector<int> rod = props.getInts(kOfxImagePropRegionOfDefinition);
	if (bounds.size() == 4) {
		desc.bounds = RectI{bounds[0], bounds[1], bounds[2], bounds[3]};
	}
	desc.regionOfDefinition = rod.size() == 4 ? RectI{rod[0], rod[1], rod[2], rod[3]} : desc.bounds;
	parseOfxBitDepth(props.getString(kOfxImageEffectPropPixelDepth, std::string(kOfxBitDepthFloat), 0), desc.depth);
	parseOfxComponents(props.getString(kOfxImageEffectPropComponents, std::string(kOfxImageComponentRGBA), 0), desc.components);
	parseOfxPremultiplication(props.getString(kOfxImageEffectPropPreMultiplication, std::string(kOfxImagePreMultiplied), 0), desc.premultiplication);
	const double par = props.getDouble(kOfxImagePropPixelAspectRatio, 1.0, 0);
	desc.pixelAspect = par > 0.0 ? par : 1.0;  // Q-OFX-ANY-017
	desc.field = args.field;                   // Q-OFX-ANY-016: never from the image.
	desc.renderScale = args.renderScale;
	void* data = props.getPointer(kOfxImagePropData).value_or(nullptr);
	const int rowBytes = props.getInt(kOfxImagePropRowBytes, 0, 0);
	desc.components = imageComponents(desc, rowBytes);
	if (args.gpu != GpuApi::None) {
		outGpu.api = args.gpu;
		outGpu.queue = args.gpuQueue;
		outGpu.handle = data;
		outGpu.desc = desc;
		outGpu.rowBytes = rowBytes;
		outGpu.needsIntermediateCopy = needsIntermediateCopy;
		outView = ImageView{};
		outView.desc = desc;
	} else {
		outView.desc = desc;
		outView.data = static_cast<std::uint8_t*>(data);
		outView.rowBytes = rowBytes != 0 ? rowBytes : static_cast<std::ptrdiff_t>(desc.minimumRowBytes());
		outGpu = GpuImage{};
	}
	return data != nullptr;
}

OFXGRIP_NAMESPACE_END
