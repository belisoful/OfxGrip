// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "PremultipliedFrame.hpp"

#include <ofxgrip/ofx/effect/RenderStage.hpp>

#include <utility>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

using ofxgrip::InputImage;

Error convert(ofxgrip::RenderFrame& native, PixelOperation operation, const KernelImage& from, const KernelImage& to, const RectI& window)
{
	ofxgrip::PixelStage stage;
	stage.operation = operation;
	stage.image = from;
	stage.destination = to;
	stage.window = window;
	return ofxgrip::runRenderStage(native, std::move(stage));
}

/*! Gives the frame other images while it lives. */
class ImageSwap {
public:
	ImageSwap(ofxgrip::RenderFrame& frame, const KernelImage& output, std::vector<InputImage> inputs)
	: frame_(frame), output_(std::exchange(frame.output, output.cpu)), outputGpu_(std::exchange(frame.outputGpu, output.gpu)), inputs_(std::exchange(frame.inputs, std::move(inputs)))
	{
	}
	~ImageSwap()
	{
		frame_.output = output_;
		frame_.outputGpu = outputGpu_;
		frame_.inputs.swap(inputs_);
	}
	ImageSwap(const ImageSwap&) = delete;
	ImageSwap& operator=(const ImageSwap&) = delete;

private:
	ofxgrip::RenderFrame& frame_;
	ImageView output_;
	ofxgrip::GpuImage outputGpu_;
	std::vector<InputImage> inputs_;
};

}  // namespace

Error makePremultipliedImage(KernelImage like, KernelImage& out)
{
	like.cpu.desc.depth = BitDepth::Float;
	const ofxgrip::ImageDesc from = like.desc();
	if (Error error = ofxgrip::makeStageImage(like, out)) {
		return error;
	}
	for (ofxgrip::ImageDesc* desc : {&out.cpu.desc, &out.gpu.desc}) {
		desc->premultiplication = ofxgrip::Premultiplication::Premultiplied;
		desc->regionOfDefinition = from.regionOfDefinition;
		desc->pixelAspect = from.pixelAspect;
		desc->field = from.field;
		desc->renderScale = from.renderScale;
	}
	return Error::none();
}

Error premultipliedImage(const RenderFrame& frame, const KernelImage& straight, KernelImage& out)
{
	if (!straight.connected || straight.bounds().empty()) {
		out = {};
		return Error::none();
	}
	KernelImage made;
	if (Error error = makePremultipliedImage(straight, made)) {
		return error;
	}
	if (Error error = convert(frame.native(), PixelOperation::Premultiply, straight, made, straight.bounds())) {
		return error;
	}
	out = std::move(made);
	return Error::none();
}

Error writePremultiplied(const RenderFrame& frame, const KernelImage& image)
{
	return convert(frame.native(), PixelOperation::Unpremultiply, image, frame.output().forKernel(), frame.grid().toPixels(frame.area()));
}

Error renderPremultiplied(const RenderFrame& frame, std::optional<LayerRequest> source, const RectI& bounds, const std::function<Error(ofxgrip::RenderFrame& native)>& work)
{
	ofxgrip::RenderFrame& native = frame.native();
	const KernelImage& output = frame.output().forKernel();
	KernelImage target = output;
	if (!output.isGpu() && !bounds.empty()) {
		target.cpu.desc.bounds = bounds;
	}
	if (Error error = makePremultipliedImage(target, target)) {
		return error;
	}
	if (!target.isGpu()) {
		target.cpu.clear();
	}
	std::vector<InputImage> inputs;
	KernelImage read;
	if (source) {
		if (Error error = premultipliedImage(frame, frame.kernelImage(*source), read)) {
			return error;
		}
	}
	if (read.connected) {
		InputImage& image = inputs.emplace_back();
		image.connected = true;
		image.time = native.args.time;
		ofxgrip::replacePixels(image, read);
	}
	{
		const ImageSwap swap(native, target, std::move(inputs));
		if (Error error = work(native)) {
			return error;
		}
	}
	return writePremultiplied(frame, target);
}

OFXGRIP_AEGRIP_NAMESPACE_END
