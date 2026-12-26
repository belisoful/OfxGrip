// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/InferenceGenerator.hpp>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

std::map<std::string, InferenceItem> InferenceGenerator::generatorInputs(const RenderSnapshot&) const
{
	return {};
}

Error InferenceGenerator::writePlaceholder(RenderContext& context, const RectI& window)
{
	const ImageView target = context.output.subView(window);
	if (target.valid()) {
		target.clear();
	}
	return Error::none();
}

std::string InferenceGenerator::inputsSignature(const std::map<std::string, InferenceItem>& inputs)
{
	std::string out;
	for (const auto& [key, item] : inputs) {
		out += "|in:" + key + "=";
		out += item.isImage() ? "#" + InferenceDiskCache::key({}, item.image->view()) : item.value.toString();
	}
	return out;
}

Error InferenceGenerator::render(RenderContext& context)
{
	if (context.outputIsGpu() || !context.output.valid()) {
		return Error::make(ErrorCode::Unsupported, "An inference generator renders CPU frames");
	}
	const RectI window = renderWindowOf(context);
	const std::shared_ptr<InferenceBackend> backend = inferenceBackend();
	if (!backend->isReady()) {
		return writePlaceholder(context, window);
	}
	std::map<std::string, InferenceItem> inputs = generatorInputs(context.snapshot);
	const std::string signature = cacheSignature(context.snapshot, *backend) + inputsSignature(inputs);
	const Error e = renderFrame(context, window, backend, signature, [&inputs](InferenceRequest& request, ImageView&) {
		request.inputs = std::move(inputs);
		return Error::none();
	});
	if (e.ok() || e.code() == ErrorCode::Cancelled) {
		return e;
	}
	context.services.log().warning("The generator draws its placeholder: " + e.describe());
	return writePlaceholder(context, window);
}

OFXGRIP_FXGRIP_NAMESPACE_END
