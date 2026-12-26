// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Analysis.hpp
	@brief The feature that keeps an instance's per-frame analysis, and the pass that fills it.

	Introduced in OfxGrip 0.5.0. OpenFX has no analysis driven by the host, so the effect runs its own
	pass from a parameter action, such as a push button. The pass runs inside the action, reports
	through the progress suite, and stops when the host asks for an abort. It fetches images outside a
	render. A host that refuses gets an error, and the pass stores nothing for the frame.

	The records are saved with the instance under `ofxgrip.analysis`. A large record spills to the
	plug-in's cache folder under a UUID the store carries, so the files are found again when the
	project reopens on the same machine.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/ofx/components/Priority.hpp>
#include <ofxgrip/core/FrameData.hpp>
#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/ofx/components/Component.hpp>

#include <functional>
#include <optional>
#include <string>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! What to analyze. Empty bounds mean the instance's whole time range. */
struct AnalysisRequest {
	std::string clip{"Source"};
	Time first{0};
	Time last{-1};       /*!< Below `first` means the end of the time range. */
	double step{1.0};
	bool backward{false};
	bool clearFirst{true};  /*!< Drop the stored records before the pass. */
};

/*! What a pass did. */
struct AnalysisResult {
	long framesAnalyzed{0};
	long framesStored{0};
	bool aborted{false};
	Error error;
};

/*! The work of a pass. */
class AnalysisPass {
public:
	virtual ~AnalysisPass() = default;
	/*! Runs once the request is accepted, with the time of the first frame. */
	virtual void began(Time first) { (void)first; }
	/*! Analyzes a frame. Sets `store` to keep `record` for it. An error ends the pass. */
	virtual Error analyze(const ImageView& frame, Time time, long frameIndex, Bytes& record, bool& store) = 0;
	/*! Runs after the last frame, also after an abort or an error. */
	virtual Error ended() { return Error::none(); }
};

class Analysis : public Component {
public:
	/*! The state key the encoded records are saved under. */
	static constexpr std::string_view kPersistenceKey = "ofxgrip.analysis";
	static constexpr int kPriority = kPriorityFrameworkCapture;

	int priority() const noexcept override { return kPriority; }
	Error created(ImageEffect& effect) override;
	Error flush(ImageEffect& effect) override;
	Error syncPrivateData(ImageEffect& effect) override { return flush(effect); }

	/*! Runs a pass over a clip. Call it where the host allows a parameter write. */
	AnalysisResult run(ImageEffect& effect, const AnalysisRequest& request, AnalysisPass& pass);
	using AnalyzeFrame = std::function<Error(const ImageView& frame, Time time, long frameIndex, Bytes& record, bool& store)>;
	AnalysisResult run(ImageEffect& effect, const AnalysisRequest& request, AnalyzeFrame analyze);

	FrameData& data() noexcept { return data_; }
	const FrameData& data() const noexcept { return data_; }
	/*! Whether the instance opened with saved records. */
	bool loadedFromDocument() const noexcept { return loadedFromDocument_; }
	/*! The record for a time: the latest at or before its frame index, or none. */
	std::optional<Bytes> recordAt(Time time) const;
	/*! Saves the records at the next flush, changed or not. */
	void markDirty() noexcept { dirtyOverride_ = true; }

private:
	FrameData data_;
	bool loadedFromDocument_{false};
	bool dirtyOverride_{false};
};

OFXGRIP_NAMESPACE_END
