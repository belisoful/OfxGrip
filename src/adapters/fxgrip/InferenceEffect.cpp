// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/InferenceEffect.hpp>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

InferenceEffect::InferenceEffect() = default;

InferenceEffect::~InferenceEffect() = default;

void InferenceEffect::setInferenceBackend(std::shared_ptr<InferenceBackend> backend)
{
	pass_.setBackend(backend ? std::move(backend) : std::make_shared<PassthroughInferenceBackend>(inputImageName(), outputImageName()));
}

std::map<std::string, Value> InferenceEffect::inferenceParameters(const RenderSnapshot&) const
{
	return {};
}

std::string InferenceEffect::cacheSignature(const RenderSnapshot& snapshot, const InferenceBackend& backend) const
{
	return InferencePass::signature(snapshot, backend, inferenceParameters(snapshot));
}

RectI InferenceEffect::renderWindowOf(const RenderContext& context) noexcept
{
	return InferencePass::window(context);
}

Error InferenceEffect::render(RenderContext& context)
{
	if (context.outputIsGpu() || !context.output.valid()) {
		return Error::make(ErrorCode::Unsupported, "An inference effect renders CPU frames");
	}
	const InputImage* source = context.source();
	const RectI window = renderWindowOf(context);
	if (!InferencePass::readable(source)) {
		return InferencePass::clear(context, window);
	}
	const std::shared_ptr<InferenceBackend> backend = inferenceBackend();
	if (!backend->isReady()) {
		return convertInferenceImage(source->view, context.output, window);
	}
	return renderFrame(context, window, backend, cacheSignature(context.snapshot, *backend), source->view, InferencePass::copying(source->view, inputImageName()));
}

Error InferenceEffect::renderFrame(RenderContext& context, const RectI& window, const std::shared_ptr<InferenceBackend>& backend, const std::string& signature, const ImageView& source, const RequestBuilder& build)
{
	return pass_.render(context, {.backend = backend, .window = window, .signature = signature, .source = source, .parameters = inferenceParameters(context.snapshot), .outputName = outputImageName(), .build = build}, context.services.log(), context.services.paths());
}

OFXGRIP_FXGRIP_NAMESPACE_END
