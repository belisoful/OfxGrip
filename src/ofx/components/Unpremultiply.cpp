// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/components/Unpremultiply.hpp>

#include <ofxgrip/ofx/effect/ImageEffect.hpp>
#include <ofxgrip/ofx/effect/KernelBackends.hpp>
#include <ofxgrip/ofx/effect/RenderStage.hpp>

OFXGRIP_NAMESPACE_BEGIN

namespace {

const ImageDesc& descOf(const InputImage& image)
{
	return image.isGpu() ? image.gpu.desc : image.view.desc;
}

}  // namespace

bool Unpremultiply::on(const RenderSnapshot& snapshot) const
{
	return on_ ? on_.in(snapshot, options_.defaultOn) : options_.defaultOn;
}

void Unpremultiply::describe(ContextDescriptor& context)
{
	registerKernelBackends();
	if (options_.parameter) {
		on_ = context.params().addBoolean("unpremultiply").label("Unpremultiply").hint("Divides the color by the alpha before the effect, and multiplies it after").defaultValue(options_.defaultOn).parent(options_.parent);
	}
}

bool Unpremultiply::rendersOn(GpuApi api) const
{
	return renderStageRunsOn(api);
}

Error Unpremultiply::rendering(ImageEffect&, RenderFrame& frame)
{
	if (!on(frame.snapshot)) {
		return Error::none();
	}
	for (const std::string& clip : options_.clips) {
		const Error filtered = frame.filterInput(clip, [&frame](InputImage& image, std::shared_ptr<void>& owner) {
			if (descOf(image).premultiplication != Premultiplication::Premultiplied || descOf(image).components != Components::RGBA) {
				return Error::none();
			}
			PixelStage stage;
			stage.operation = PixelOperation::Unpremultiply;
			stage.image = stageImage(&image);
			if (Error e = makeStageImage(stage.image, stage.destination)) {
				return e;
			}
			stage.destination.cpu.desc.premultiplication = Premultiplication::Unpremultiplied;
			stage.destination.gpu.desc.premultiplication = Premultiplication::Unpremultiplied;
			replacePixels(image, stage.destination);
			owner = stage.destination.owner;
			return runRenderStage(frame, std::move(stage));
		});
		if (filtered) {
			return filtered;
		}
	}
	return Error::none();
}

Error Unpremultiply::rendered(ImageEffect&, RenderFrame& frame)
{
	const ImageDesc& output = frame.outputIsGpu() ? frame.outputGpu.desc : frame.output.desc;
	if (!on(frame.snapshot) || output.premultiplication != Premultiplication::Premultiplied || output.components != Components::RGBA) {
		return Error::none();
	}
	PixelStage stage;
	stage.operation = PixelOperation::Premultiply;
	return runRenderStage(frame, std::move(stage));
}

OFXGRIP_NAMESPACE_END
