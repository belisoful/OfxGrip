// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/Analysis.hpp>

#include <ofxgrip/adapters/fxgrip/ObjectTrackerAnalysis.hpp>
#include <ofxgrip/adapters/fxgrip/Effect.hpp>

#include <utility>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

/*! Runs the manifest's object trackers and the effect's hook over each frame. */
class EffectPass final : public AnalysisPass {
public:
	explicit EffectPass(Effect& effect) : effect_(effect), trackers_(effect.services().parameters()) {}

	void began(Time first) override { trackers_.begin(first); }
	Error analyze(const ImageView& frame, Time time, long frameIndex, Bytes& record, bool& store) override
	{
		if (trackers_.active()) {
			trackers_.analyze(frame, time, frameIndex, toCanonical(frame.desc.regionOfDefinition, {1, 1}, frame.desc.pixelAspect));
		}
		return effect_.onAnalyzeFrame(frame, time, frameIndex, record, store);
	}
	Error ended() override { return trackers_.end(); }

private:
	Effect& effect_;
	ObjectTrackerAnalysis trackers_;
};

}  // namespace

AnalysisResult runAnalysis(Effect& effect, const AnalysisRequest& request)
{
	Analysis* analysis = effect.analysisFeature();
	if (analysis == nullptr) {
		AnalysisResult result;
		result.error = Error::make(ErrorCode::Unsupported, "The effect has no analysis store; declare an analyzer control or set the analysis property");
		return result;
	}
	EffectPass pass(effect);
	return analysis->run(effect.nativeEffect(), request, pass);
}

OFXGRIP_FXGRIP_NAMESPACE_END
