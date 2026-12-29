// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Analysis.hpp
	@brief The feature that reads a layer frame by frame at a click, and keeps a record for each frame.

	Introduced in OfxGrip 0.5.0.

		void setup(EffectDescriptor& d) override { analysis_ = &d.add<Analysis>(paths); }
		Error paramChanged(ParamChange& change) const override
		{
			BrightnessPass pass;
			return change.is(analyze_) ? analysis_->run(change, {}, pass).error : Error::none();
		}
		Error preRender(PreRender& pre) const override
		{
			pre.keep(analysis_->records(pre.value(kInstanceState)));
			...

	@discussion OpenFX runs no analysis for an effect. The pass runs inside the user's click, with the host's
	progress window. The host renders each frame the pass asks for. The records are part of the effect's
	keyed data (`kInstanceState`), so they follow undo and copies, and a render that reads them renders again
	when they change. A host that gives no image outside a render ends the pass with an error.
	OfxGrip's own `Analysis` component keeps its records in the instance's state, which no host undoes.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/EffectFeature.hpp>
#include <ofxgrip/adapters/aegrip/features/StoredFrames.hpp>
#include <ofxgrip/ofx/features/Analysis.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

using ofxgrip::AnalysisPass;
using ofxgrip::AnalysisResult;
using ofxgrip::Bytes;
using ofxgrip::ImageView;
using ofxgrip::Time;

/*! What to analyze. Times are the host's frames. */
struct AnalysisRequest {
	std::optional<Time> first{};  /*!< Without one, the start of the effect's time range. */
	std::optional<Time> last{};   /*!< Without one, the last frame of that range. */
	double step{1.0};
	bool backward{false};
	bool clearFirst{true};      /*!< Drop the stored records. */
	std::string title{"Analyzing"};  /*!< The progress window's. */
};

/*! What a pass reads from. */
struct AnalysisInput {
	/*! The first and the last frame there is. */
	Time first{0};
	Time last{0};
	/*! Lends the frame at a time in frames. */
	std::function<Error(Time time, const InputUse& use)> read{};
	/*! Makes the progress window. */
	std::function<std::unique_ptr<ProgressDialog>(const std::string& title)> progress{};
};
/*! Runs a pass and puts its records into `data`. A cancel by the user keeps the records so far. */
AnalysisResult runAnalysis(const AnalysisInput& input, const AnalysisRequest& request, AnalysisPass& pass, FrameData& data);

/*! The feature. */
class Analysis final : public EffectFeature {
public:
	static constexpr std::string_view kStateKey = "aegrip.analysis";

	/*! `paths` names the cache folder for large records. Null keeps every record in the project. */
	explicit Analysis(std::shared_ptr<PathService> paths);

	void setup(EffectDescriptor& descriptor) override;
	/*! Runs a pass over the effect's input and stores the records, in one step of the undo history with the
	    click. After an error the stored records stay as they were. */
	AnalysisResult run(ParamChange& change, const AnalysisRequest& request, AnalysisPass& pass) const;
	/*! The records in an effect's keyed data, or null. */
	std::shared_ptr<const FrameData> records(const InstanceState& state) const { return frames_.in(state); }

private:
	StoredFrames frames_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
