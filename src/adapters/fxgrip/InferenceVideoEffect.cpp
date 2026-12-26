// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/InferenceVideoEffect.hpp>

#include <cctype>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

int hexValue(char c) noexcept
{
	if (c >= '0' && c <= '9') {
		return c - '0';
	}
	if (c >= 'a' && c <= 'f') {
		return c - 'a' + 10;
	}
	if (c >= 'A' && c <= 'F') {
		return c - 'A' + 10;
	}
	return -1;
}

std::string percentDecoded(std::string_view text)
{
	std::string out;
	for (std::size_t i = 0; i < text.size(); ++i) {
		if (text[i] == '%' && i + 2 < text.size()) {
			const int high = hexValue(text[i + 1]);
			const int low = hexValue(text[i + 2]);
			if (high >= 0 && low >= 0) {
				out.push_back(static_cast<char>(high * 16 + low));
				i += 2;
				continue;
			}
		}
		out.push_back(text[i]);
	}
	return out;
}

}  // namespace

std::filesystem::path clipPathFromOutput(const Value& output)
{
	if (!output.is<std::string>()) {
		return {};
	}
	const std::string& text = output.as<std::string>();
	constexpr std::string_view kScheme = "file://";
	if (text.compare(0, kScheme.size(), kScheme) == 0) {
		std::string path = percentDecoded(std::string_view(text).substr(kScheme.size()));
		// file:///C:/clip.mp4 names a Windows drive.
		if (path.size() >= 3 && path[0] == '/' && std::isalpha(static_cast<unsigned char>(path[1])) && path[2] == ':') {
			path.erase(0, 1);
		}
		return std::filesystem::path(path);
	}
	if (text.find("://") != std::string::npos) {
		return {};
	}
	return std::filesystem::path(text);
}

InferenceVideoEffect::InferenceVideoEffect()
{
	setCacheEnabled(false);
}

InferenceVideoEffect::~InferenceVideoEffect()
{
	std::lock_guard<std::mutex> lock(stateMutex_);
	++token_;
}

InferenceVideoState InferenceVideoEffect::generationState() const
{
	std::lock_guard<std::mutex> lock(stateMutex_);
	return state_;
}

double InferenceVideoEffect::generationProgress() const
{
	std::lock_guard<std::mutex> lock(stateMutex_);
	return progress_;
}

std::filesystem::path InferenceVideoEffect::generatedClip() const
{
	std::lock_guard<std::mutex> lock(stateMutex_);
	return clip_;
}

Error InferenceVideoEffect::generationError() const
{
	std::lock_guard<std::mutex> lock(stateMutex_);
	return error_;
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

void InferenceVideoEffect::moveTo(InferenceVideoState state, double progress, std::filesystem::path clip, Error error)
{
	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		state_ = state;
		progress_ = progress;
		clip_ = std::move(clip);
		error_ = std::move(error);
	}
	onGenerationStateChanged(state);
}

void InferenceVideoEffect::beginGeneration(Time time)
{
	std::uint64_t token = 0;
	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		if (state_ == InferenceVideoState::Generating) {
			return;
		}
		token = ++token_;
	}
	const std::shared_ptr<InferenceBackend> backend = inferenceBackend();
	if (!backend->isReady()) {
		moveTo(InferenceVideoState::Failed, -1, {}, Error::make(ErrorCode::MissingHostFeature, "The inference backend is not ready").with("backend", backend->identifier()));
		return;
	}
	InferenceRequest request;
	request.inputs = generationInputs(time);
	request.parameters = generationParameters(time);
	moveTo(InferenceVideoState::Generating, -1, {}, Error::none());
	InferenceResult unused;
	// The call returns at once; the completion reports the run.
	const Error queued = generation_.run(
	    backend, std::move(request), unused, []() { return true; }, [this, token](const Error& error, const InferenceResult& result) { finish(token, error, result); });
	if (!queued.ok() && queued.code() != ErrorCode::Cancelled) {
		finish(token, queued, InferenceResult{});
	}
}

void InferenceVideoEffect::finish(std::uint64_t token, const Error& error, const InferenceResult& result)
{
	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		if (token != token_) {
			return;
		}
	}
	if (!error.ok()) {
		moveTo(InferenceVideoState::Failed, -1, {}, error);
		return;
	}
	const auto output = result.outputs.find(videoOutputName());
	std::filesystem::path clip = output == result.outputs.end() ? std::filesystem::path() : clipPathFromOutput(output->second.value);
	if (clip.empty()) {
		moveTo(InferenceVideoState::Failed, -1, {}, Error::make(ErrorCode::Render, "The generation returned no clip").with("output", videoOutputName()));
		return;
	}
	moveTo(InferenceVideoState::Ready, 1, std::move(clip), Error::none());
}

void InferenceVideoEffect::cancelGeneration()
{
	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		if (state_ != InferenceVideoState::Generating) {
			return;
		}
		++token_;
	}
	moveTo(InferenceVideoState::Idle, -1, {}, Error::none());
}

void InferenceVideoEffect::resetGeneration()
{
	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		++token_;
	}
	moveTo(InferenceVideoState::Idle, -1, {}, Error::none());
}

Error InferenceVideoEffect::renderFromClip(RenderContext&, const std::filesystem::path& clip, const RectI&)
{
	return Error::make(ErrorCode::Unsupported, "The effect reads no frame from its generated clip").with("clip", clip.string());
}

Error InferenceVideoEffect::renderWithoutClip(RenderContext& context, const RectI& window)
{
	const InputImage* source = context.source();
	if (source == nullptr || !source->connected || source->isGpu() || !source->view.valid()) {
		const ImageView target = context.output.subView(window);
		if (target.valid()) {
			target.clear();
		}
		return Error::none();
	}
	return convertInferenceImage(source->view, context.output, window);
}

Error InferenceVideoEffect::render(RenderContext& context)
{
	if (context.outputIsGpu() || !context.output.valid()) {
		return Error::make(ErrorCode::Unsupported, "An inference effect renders CPU frames");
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
	const ImageView target = context.output.subView(window);
	if (target.valid()) {
		target.clear();
	}
	return Error::none();
}

OFXGRIP_FXGRIP_NAMESPACE_END
