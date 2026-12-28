// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/archetypes/InferenceClip.hpp>

#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <cctype>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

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

/*! A path of UTF-8 text. A path of a `std::string` reads the ANSI code page on Windows. */
std::filesystem::path pathFromUtf8(std::string_view text)
{
	return std::filesystem::path(std::u8string(text.begin(), text.end()));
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
		return pathFromUtf8(path);
	}
	if (text.find("://") != std::string::npos) {
		return {};
	}
	return pathFromUtf8(text);
}

InferenceClip::~InferenceClip()
{
	std::lock_guard<std::mutex> lock(mutex_);
	++token_;
}

InferenceClipState InferenceClip::state() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return state_;
}

double InferenceClip::progress() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return progress_;
}

std::filesystem::path InferenceClip::path() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return clip_;
}

Error InferenceClip::error() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return error_;
}

void InferenceClip::moveTo(InferenceClipState state, double progress, std::filesystem::path clip, Error error)
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		state_ = state;
		progress_ = progress;
		clip_ = std::move(clip);
		error_ = std::move(error);
	}
	if (observer_) {
		observer_(state);
	}
}

void InferenceClip::begin(const std::shared_ptr<InferenceBackend>& backend, const std::function<InferenceRequest()>& request, std::string outputName)
{
	std::uint64_t token = 0;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (state_ == InferenceClipState::Generating) {
			return;
		}
		token = ++token_;
	}
	if (!backend->isReady()) {
		moveTo(InferenceClipState::Failed, -1, {}, Error::make(ErrorCode::MissingHostFeature, "The inference backend is not ready").with("backend", backend->identifier()));
		return;
	}
	InferenceRequest asked = request();
	moveTo(InferenceClipState::Generating, -1, {}, Error::none());
	InferenceResult unused;
	// The call returns at once. The completion reports the run.
	const Error queued = runner_.run(
	    backend, std::move(asked), unused, []() { return true; }, [this, token, outputName](const Error& error, const InferenceResult& result) { finish(token, outputName, error, result); });
	if (!queued.ok() && queued.code() != ErrorCode::Cancelled) {
		finish(token, outputName, queued, InferenceResult{});
	}
}

void InferenceClip::finish(std::uint64_t token, const std::string& outputName, const Error& error, const InferenceResult& result)
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (token != token_) {
			return;
		}
		// A run that fails at once reports through its completion and through the call.
		++token_;
	}
	if (!error.ok()) {
		moveTo(InferenceClipState::Failed, -1, {}, error);
		return;
	}
	const auto output = result.outputs.find(outputName);
	std::filesystem::path clip = output == result.outputs.end() ? std::filesystem::path() : clipPathFromOutput(output->second.value);
	if (clip.empty()) {
		moveTo(InferenceClipState::Failed, -1, {}, Error::make(ErrorCode::Render, "The generation returned no clip").with("output", outputName));
		return;
	}
	moveTo(InferenceClipState::Ready, 1, std::move(clip), Error::none());
}

void InferenceClip::cancel()
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (state_ != InferenceClipState::Generating) {
			return;
		}
		++token_;
	}
	moveTo(InferenceClipState::Idle, -1, {}, Error::none());
}

void InferenceClip::reset()
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		++token_;
	}
	moveTo(InferenceClipState::Idle, -1, {}, Error::none());
}

Error InferenceClip::save(PersistenceService& state)
{
	std::unique_lock<std::mutex> lock(mutex_);
	if (saving_) {
		return Error::none();
	}
	saving_ = true;
	Error e;
	// The state asks the host for a sync, so no lock is held across the store. A clip that moves
	// meanwhile is stored by the next turn.
	while (!e && clip_ != saved_) {
		const std::filesystem::path clip = clip_;
		lock.unlock();
		const std::u8string text = clip.u8string();
		e = text.empty() ? state.remove(kPersistenceKey) : state.store(kPersistenceKey, Bytes(text.begin(), text.end()));
		lock.lock();
		if (!e) {
			saved_ = clip;
		}
	}
	saving_ = false;
	return e;
}

void InferenceClip::restore(PersistenceService& state)
{
	Bytes stored;
	if (!state.load(kPersistenceKey, stored).ok() || stored.empty()) {
		return;
	}
	const std::filesystem::path clip(std::u8string(stored.begin(), stored.end()));
	std::lock_guard<std::mutex> lock(mutex_);
	state_ = InferenceClipState::Ready;
	progress_ = 1;
	clip_ = clip;
	saved_ = clip;
}

Error SavedInferenceClip::created(ImageEffect& effect)
{
	clip_.restore(effect.host().state());
	return Error::none();
}

Error SavedInferenceClip::flush(ImageEffect& effect)
{
	return clip_.save(effect.host().state());
}

void SavedInferenceClip::clipPreferences(ImageEffect&, std::optional<ClipPreferences>& answer)
{
	if (!answer) {
		answer.emplace();
	}
	answer->frameVarying = true;
}

OFXGRIP_NAMESPACE_END
