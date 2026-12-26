// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/archetypes/InferenceImageEffect.hpp>

#include <utility>

OFXGRIP_NAMESPACE_BEGIN

void InferenceImageEffect::prepare(EffectDescriptor& effect)
{
	effect.tiles = false;
}

Error InferenceImageEffect::filter(RenderFrame& frame, const InputImage& source)
{
	if (frame.outputIsGpu() || !frame.output.valid()) {
		return Error::make(ErrorCode::Unsupported, "An inference effect renders CPU frames");
	}
	const RectI window = InferencePass::window(frame);
	if (!InferencePass::readable(&source)) {
		return InferencePass::clear(frame, window);
	}
	const std::shared_ptr<InferenceBackend> backend = pass().backend();
	if (!backend->isReady()) {
		return convertInferenceImage(source.view, frame.output, window);
	}
	return pass().render(frame, {.backend = backend, .window = window, .signature = signature(frame.snapshot, *backend), .source = source.view, .parameters = modelParameters(frame.snapshot), .outputName = outputName(), .build = InferencePass::copying(source.view, inputName())}, host().log(), host().paths());
}

void InferenceImageGenerator::prepare(EffectDescriptor& effect)
{
	effect.tiles = false;
}

Error InferenceImageGenerator::render(RenderFrame& frame)
{
	if (frame.outputIsGpu() || !frame.output.valid()) {
		return Error::make(ErrorCode::Unsupported, "An inference generator renders CPU frames");
	}
	const RectI window = InferencePass::window(frame);
	const std::shared_ptr<InferenceBackend> backend = pass().backend();
	if (!backend->isReady()) {
		return placeholder(frame, window);
	}
	std::map<std::string, InferenceItem> inputs = modelInputs(frame.snapshot);
	const std::string key = signature(frame.snapshot, *backend) + InferencePass::inputsSignature(inputs);
	const auto build = [&inputs](InferenceRequest& request) {
		request.inputs = std::move(inputs);
		return Error::none();
	};
	const Error e = pass().render(frame, {.backend = backend, .window = window, .signature = key, .source = {}, .parameters = modelParameters(frame.snapshot), .outputName = outputName(), .build = build}, host().log(), host().paths());
	if (e.ok() || e.code() == ErrorCode::Cancelled) {
		return e;
	}
	host().log().warning("The generator draws its placeholder: " + e.describe());
	return placeholder(frame, window);
}

InferenceSequenceEffect::InferenceSequenceEffect()
: clip_([this](InferenceClipState state) {
	if (state == InferenceClipState::Failed) {
		host().log().warning("The clip was not made: " + clip_.error().describe());
	}
	clipChanged(state);
})
{
}

void InferenceSequenceEffect::prepare(EffectDescriptor& effect)
{
	effect.tiles = false;
}

void InferenceSequenceEffect::prepareContext(ContextDescriptor& context)
{
	context.add<SavedInferenceClip>(clip_);
}

void InferenceSequenceEffect::begin(Time time)
{
	const auto request = [this, time] {
		InferenceRequest asked;
		asked.inputs = clipInputs(time);
		asked.parameters = clipParameters(time);
		return asked;
	};
	clip_.begin(backend_, request, outputName());
}

Error InferenceSequenceEffect::filter(RenderFrame& frame, const InputImage& source)
{
	if (frame.outputIsGpu() || !frame.output.valid()) {
		return Error::make(ErrorCode::Unsupported, "An inference effect renders CPU frames");
	}
	if (Error e = clip_.save(host().state())) {
		host().log().warning("The clip is not saved with the instance: " + e.describe());
	}
	const RectI window = InferencePass::window(frame);
	if (const std::filesystem::path file = clip_.path(); !file.empty()) {
		const Error e = renderClip(frame, file, window);
		if (e.ok() || e.code() == ErrorCode::Cancelled) {
			return e;
		}
		host().log().warning("The clip frame falls back: " + e.describe());
	}
	return InferencePass::readable(&source) ? convertInferenceImage(source.view, frame.output, window) : InferencePass::clear(frame, window);
}

OFXGRIP_NAMESPACE_END
