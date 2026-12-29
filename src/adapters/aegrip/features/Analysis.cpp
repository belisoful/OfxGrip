// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/features/Analysis.hpp>

#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

/*! A pass over more frames than a day has is a wrong request. */
constexpr double kMostFrames = 24.0 * 60 * 60 * 60;

/*! The time of a frame number, which can lie between two frames. */
std::optional<HostTime> timeOf(Time frames, Rational rate)
{
	constexpr std::int64_t kParts = 1000;
	return HostTime::ofFrame(static_cast<std::int64_t>(std::llround(frames * static_cast<double>(kParts))), Rational{rate.num * kParts, rate.den});
}

}  // namespace

AnalysisResult runAnalysis(const AnalysisInput& input, const AnalysisRequest& request, AnalysisPass& pass, FrameData& data)
{
	AnalysisResult result;
	const Time first = request.first.value_or(input.first);
	const Time last = request.last.value_or(input.last);
	const double step = request.step > 0 ? request.step : 1;
	const double steps = std::floor((last - first) / step);
	if (!(steps >= 0 && steps < kMostFrames)) {
		result.error = Error::make(ErrorCode::Value, "There is nothing to analyze.", "the analysis range is empty or too long");
		return result;
	}
	const auto count = static_cast<long>(steps) + 1;
	const std::unique_ptr<ProgressDialog> progress = input.progress(request.title);
	pass.began(request.backward ? last : first);
	for (long i = 0; i < count && !result.aborted; ++i) {
		const double offset = static_cast<double>(i) * step;
		const Time time = request.backward ? last - offset : first + offset;
		if (!progress->update(static_cast<double>(i) / static_cast<double>(count))) {
			result.aborted = true;
			break;
		}
		const auto frameIndex = static_cast<long>(std::floor(time + 1e-9));
		Bytes record;
		bool store = false;
		if (Error error = input.read(time, [&](const ImageView& frame) { return pass.analyze(frame, time, frameIndex, record, store); })) {
			result.aborted = error.code() == ErrorCode::Cancelled;
			if (!result.aborted) {
				result.error = error.with("frame", std::to_string(time));
			}
			break;
		}
		++result.framesAnalyzed;
		if (store) {
			data.set(frameIndex, std::move(record));
			++result.framesStored;
		}
	}
	if (Error error = pass.ended(); error && !result.error) {
		result.error = std::move(error);
	}
	return result;
}

Analysis::Analysis(std::shared_ptr<PathService> paths) : frames_(std::string(kStateKey), std::move(paths), "analysis") {}

void Analysis::setup(EffectDescriptor& descriptor)
{
	if (!descriptor.state) {
		descriptor.state.emplace();
	}
}

AnalysisResult Analysis::run(ParamChange& change, const AnalysisRequest& request, AnalysisPass& pass) const
{
	const Rational rate = change.frameRate();
	std::pair<Time, Time> range{0, std::max(0.0, std::ceil(change.duration().frames(rate) - 1e-6) - 1)};
	if (ImageEffect* native = change.native()) {
		// OpenFX counts in the project's frames, so an effect seldom starts at 0.
		range = native->host().time().timeBounds();
	}
	const AnalysisInput input{range.first, range.second,
	                          [&](Time time, const InputUse& use) {
		                          const std::optional<HostTime> at = timeOf(time, rate);
		                          return at ? change.readInput(*at, use) : Error::make(ErrorCode::Value, "The effect failed.", "the time does not fit");
	                          },
	                          [&](const std::string& title) { return change.startProgress(title); }};
	const std::shared_ptr<const FrameData> before = request.clearFirst ? nullptr : records(change.value(kInstanceState));
	FrameData data = before == nullptr ? frames_.make() : frames_.copy(*before);
	if (rate.value() > 0) {
		data.frameDuration = 1 / rate.value();
	}
	AnalysisResult result = runAnalysis(input, request, pass, data);
	if (result.error) {
		return result;
	}
	// The pass can have changed the keyed data.
	InstanceState state = change.value(kInstanceState);
	state.entries.insert_or_assign(frames_.key(), StoredFrames::encode(data));
	result.error = change.set(kInstanceState, std::move(state));
	return result;
}

OFXGRIP_AEGRIP_NAMESPACE_END
