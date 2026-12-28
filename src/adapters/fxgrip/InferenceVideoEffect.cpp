// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/InferenceVideoEffect.hpp>
#include <ofxgrip/core/PathText.hpp>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

InferenceVideoEffect::InferenceVideoEffect() : clip_([this](InferenceVideoState state) { onGenerationStateChanged(state); })
{
	setCacheEnabled(false);
}

InferenceVideoEffect::~InferenceVideoEffect() = default;

void InferenceVideoEffect::prepareContext(ContextDescriptor& context)
{
	context.add<SavedInferenceClip>(clip_);
}

std::map<std::string, InferenceItem> InferenceVideoEffect::generationInputs(Time)
{
	return {};
}

std::map<std::string, Value> InferenceVideoEffect::generationParameters(Time)
{
	return {};
}

void InferenceVideoEffect::onGenerationStateChanged(InferenceVideoState) {}

void InferenceVideoEffect::beginGeneration(Time time)
{
	const auto request = [this, time] {
		InferenceRequest asked;
		asked.inputs = generationInputs(time);
		asked.parameters = generationParameters(time);
		return asked;
	};
	clip_.begin(inferenceBackend(), request, videoOutputName());
}

Error InferenceVideoEffect::renderFromClip(RenderContext&, const std::filesystem::path& clip, const RectI&)
{
	return Error::make(ErrorCode::Unsupported, "The effect reads no frame from its generated clip").with("clip", pathText(clip));
}

Error InferenceVideoEffect::renderWithoutClip(RenderContext& context, const RectI& window)
{
	const InputImage* source = context.source();
	return InferencePass::readable(source) ? convertInferenceImage(source->view, context.output, window) : InferencePass::clear(context, window);
}

Error InferenceVideoEffect::render(RenderContext& context)
{
	if (context.outputIsGpu() || !context.output.valid()) {
		return Error::make(ErrorCode::Unsupported, "An inference effect renders CPU frames");
	}
	if (Error e = clip_.save(context.services.persistence())) {
		context.services.log().warning("The clip is not saved with the instance: " + e.describe());
	}
	const RectI window = renderWindowOf(context);
	const std::filesystem::path clip = generatedClip();
	if (clip.empty()) {
		return renderWithoutClip(context, window);
	}
	const Error e = renderFromClip(context, clip, window);
	if (e.ok() || e.code() == ErrorCode::Cancelled) {
		return e;
	}
	context.services.log().warning("The clip frame falls back: " + e.describe());
	return renderWithoutClip(context, window);
}

Error InferenceVideoGenerator::writePlaceholder(RenderContext& context, const RectI& window)
{
	return InferencePass::clear(context, window);
}

OFXGRIP_FXGRIP_NAMESPACE_END
