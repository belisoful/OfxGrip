// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/features/Analysis.hpp>

#include "StoredFrames.hpp"

#include <ofxgrip/core/Number.hpp>
#include <ofxgrip/ofx/effect/ClipInstance.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <cmath>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! The index a record of a time is stored under. OpenFX counts time in frames. */
long frameIndexOf(Time time)
{
	return integerFrom<long>(std::floor(time + 1e-9));
}

class CalledPass final : public AnalysisPass {
public:
	explicit CalledPass(Analysis::AnalyzeFrame analyze) : analyze_(std::move(analyze)) {}
	Error analyze(const ImageView& frame, Time time, long frameIndex, Bytes& record, bool& store) override { return analyze_(frame, time, frameIndex, record, store); }

private:
	Analysis::AnalyzeFrame analyze_;
};

}  // namespace

Error Analysis::created(ImageEffect& effect)
{
	const LoadedFrames loaded = loadStoredFrames(effect.host(), kPersistenceKey, "analysis", "analysis", data_);
	loadedFromDocument_ = loaded.found;
	dirtyOverride_ = dirtyOverride_ || loaded.fresh;
	const double rate = effect.host().time().frameRate();
	if (!loadedFromDocument_ && rate > 0.0) {
		data_.frameDuration = 1.0 / rate;
	}
	return Error::none();
}

Error Analysis::flush(ImageEffect& effect)
{
	if (!data_.dirty() && !dirtyOverride_) {
		return Error::none();
	}
	if (Error e = effect.host().state().store(kPersistenceKey, data_.encode())) {
		return e;
	}
	data_.clearDirty();
	dirtyOverride_ = false;
	return Error::none();
}

std::optional<Bytes> Analysis::recordAt(Time time) const
{
	return data_.latestAtOrBefore(frameIndexOf(time));
}

AnalysisResult Analysis::run(ImageEffect& effect, const AnalysisRequest& request, AnalyzeFrame analyze)
{
	CalledPass pass(std::move(analyze));
	return run(effect, request, pass);
}

AnalysisResult Analysis::run(ImageEffect& effect, const AnalysisRequest& request, AnalysisPass& pass)
{
	AnalysisResult result;
	HostInstance& host = effect.host();
	const ClipInstance source(host, request.clip);
	if (!source.exists()) {
		result.error = Error::make(ErrorCode::NotFound, "No such clip").with("clip", request.clip);
		return result;
	}
	const Time first = request.first;
	const Time last = request.last < request.first ? host.time().timeBounds().second : request.last;
	const double step = request.step > 0.0 ? request.step : 1.0;
	if (last < first) {
		result.error = Error::make(ErrorCode::Value, "The analysis range is empty");
		return result;
	}
	startNewFiles(data_, !request.clearFirst);
	const long count = integerFrom<long>(std::floor((last - first) / step) + 1);
	host.log().info("Analyzes " + std::to_string(count) + " frames of " + request.clip + " from " + std::to_string(first) + " to " + std::to_string(last));
	pass.began(request.backward ? last : first);
	FeedbackService& feedback = host.feedback();
	feedback.progressStart("Analyzing");
	for (long i = 0; i < count; ++i) {
		const Time time = request.backward ? last - static_cast<double>(i) * step : first + static_cast<double>(i) * step;
		if (feedback.abortRequested()) {
			result.aborted = true;
			break;
		}
		HostFrame fetched;
		if (Error e = source.image(time, fetched)) {
			result.error = e.with("time", std::to_string(time));
			break;
		}
		const long frameIndex = frameIndexOf(time);
		Bytes record;
		bool store = false;
		if (Error e = pass.analyze(fetched.view, time, frameIndex, record, store)) {
			result.error = e.with("time", std::to_string(time));
			break;
		}
		++result.framesAnalyzed;
		if (store) {
			data_.set(frameIndex, std::move(record));
			++result.framesStored;
		}
		if (feedback.progressUpdate(static_cast<double>(i + 1) / static_cast<double>(count)).isCancellation()) {
			result.aborted = true;
			break;
		}
	}
	feedback.progressEnd();
	if (Error e = pass.ended(); e && !result.error) {
		result.error = std::move(e);
	}
	markDirty();
	return result;
}

OFXGRIP_NAMESPACE_END
