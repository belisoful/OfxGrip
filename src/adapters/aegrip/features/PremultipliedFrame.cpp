// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "PremultipliedFrame.hpp"

#include <ofxgrip/ofx/effect/RenderStage.hpp>

#include <utility>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

using ofxgrip::InputImage;
using ofxgrip::PixelOperation;

/*! An image for premultiplied color on the device of `like`. */
Error makeImage(KernelImage like, KernelImage& out)
{
	like.cpu.desc.depth = BitDepth::Float;
	if (Error error = ofxgrip::makeStageImage(like, out)) {
		return error;
	}
	out.cpu.desc.premultiplication = ofxgrip::Premultiplication::Premultiplied;
	out.gpu.desc.premultiplication = ofxgrip::Premultiplication::Premultiplied;
	return Error::none();
}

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

Error renderPremultiplied(const RenderFrame& frame, std::optional<LayerRequest> source, const RectI& bounds, const std::function<Error(ofxgrip::RenderFrame& native)>& work)
{
	ofxgrip::RenderFrame& native = frame.native();
	const KernelImage& output = frame.output().forKernel();
	const RectI window = frame.grid().toPixels(frame.area());
	KernelImage target = output;
	if (!output.isGpu() && !bounds.empty()) {
		target.cpu.desc.bounds = bounds;
	}
	if (Error error = makeImage(target, target)) {
		return error;
	}
	if (!target.isGpu()) {
		target.cpu.clear();
	}
	std::vector<InputImage> inputs;
	KernelImage read;
	if (source && !frame.layer(*source).empty()) {
		const KernelImage& straight = frame.layer(*source).forKernel();
		if (Error error = makeImage(straight, read)) {
			return error;
		}
		if (Error error = convert(native, PixelOperation::Premultiply, straight, read, straight.bounds())) {
			return error;
		}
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
	return convert(native, PixelOperation::Unpremultiply, target, output, window);
}

OFXGRIP_AEGRIP_NAMESPACE_END
