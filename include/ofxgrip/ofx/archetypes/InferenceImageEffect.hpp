// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InferenceImageEffect.hpp
	@brief The bases of effects whose images a model makes: a filter, a generator, and a filter whose
	       model makes a whole clip.

	Introduced in OfxGrip 0.5.0. A model reads and writes the whole frame, so these effects render CPU
	frames without tiles. `InferencePass` says how a frame is cached and run.

	An effect sets its backend in `created`:

	@code
	class Upscale final : public ofxgrip::InferenceImageEffect {
	protected:
		void configure(ofxgrip::EffectDescriptor& effect) override { effect.label = "Upscale"; }
		void declare(ofxgrip::ContextDescriptor&) override {}
		ofxgrip::Error created() override { pass().setBackend(sharedBackend()); return ofxgrip::Error::none(); }
	};
	@endcode
*/
#pragma once

#include <ofxgrip/ofx/archetypes/FilterEffect.hpp>
#include <ofxgrip/ofx/archetypes/GeneratorEffect.hpp>
#include <ofxgrip/ofx/archetypes/InferenceClip.hpp>
#include <ofxgrip/ofx/archetypes/InferencePass.hpp>

#include <filesystem>
#include <map>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

/*! What the filter and the generator tell the model. */
class InferenceModel {
public:
	virtual ~InferenceModel() = default;
	InferencePass& pass() noexcept { return pass_; }
	const InferencePass& pass() const noexcept { return pass_; }
	/*! The output of the result the frame is read from. */
	virtual std::string outputName() const { return "image"; }
	/*! The model's settings for a frame, such as a seed, a strength, or a prompt. */
	virtual std::map<std::string, Value> modelParameters(const RenderSnapshot& snapshot) const { (void)snapshot; return {}; }
	/*! What a kept frame depends on beyond its time. */
	virtual std::string signature(const RenderSnapshot& snapshot, const InferenceBackend& backend) const { return InferencePass::signature(snapshot, backend, modelParameters(snapshot)); }

private:
	InferencePass pass_;
};

/*! The model changes the source. The source goes through unchanged while the backend is not ready, so
    a timeline stays usable while a model loads. */
class InferenceImageEffect : public FilterEffect, public InferenceModel {
public:
	/*! The input of the request the source goes under. */
	virtual std::string inputName() const { return "image"; }

protected:
	void prepare(EffectDescriptor& effect) override;
	Error filter(RenderFrame& frame, const InputImage& source) override;
};

/*! The model makes the image from values or images of the effect's own. A model whose image changes
    over time takes the time from one of them, because a frame is kept under its inputs. */
class InferenceImageGenerator : public GeneratorEffect, public InferenceModel {
public:
	Error render(RenderFrame& frame) override;

protected:
	void prepare(EffectDescriptor& effect) override;
	/*! The inputs of a frame's request. Called once per render. */
	virtual std::map<std::string, InferenceItem> modelInputs(const RenderSnapshot& snapshot) const { (void)snapshot; return {}; }
	/*! Draws the frame while the backend is not ready, and where a run fails. The default clears
	    `window`. */
	virtual Error placeholder(RenderFrame& frame, const RectI& window) { return InferencePass::clear(frame, window); }
};

/*! The model makes a movie file from the whole effect, once, and the effect shows the file's frames.
    The log gets the error of a run that failed. The file's path is saved with the instance
    (`InferenceClip`), so `created` can find a clip that is ready.
    An effect starts the run from an action, such as the click of a button. */
class InferenceSequenceEffect : public FilterEffect {
public:
	InferenceSequenceEffect();
	/*! The clip and its state. */
	const InferenceClip& clip() const noexcept { return clip_; }
	using ImageEffect::clip;
	void setBackend(std::shared_ptr<InferenceBackend> backend) { backend_ = std::move(backend); }

	/*! Starts the run. Call it in an action, so the inputs can read parameters. */
	void begin(Time time);
	void cancel() { clip_.cancel(); }
	void reset() { clip_.reset(); }

protected:
	void prepare(EffectDescriptor& effect) override;
	void prepareContext(ContextDescriptor& context) override;
	Error filter(RenderFrame& frame, const InputImage& source) override;
	virtual std::map<std::string, InferenceItem> clipInputs(Time time) { (void)time; return {}; }
	virtual std::map<std::string, Value> clipParameters(Time time) { (void)time; return {}; }
	/*! The output of the result that names the file. */
	virtual std::string outputName() const { return "video"; }
	/*! Runs on the thread that moved the state. An override that reads members of its class calls
	    `cancel` in that class's destructor. */
	virtual void clipChanged(InferenceClipState state) { (void)state; }
	/*! Draws a frame of the file. The source shows where it fails. */
	virtual Error renderClip(RenderFrame& frame, const std::filesystem::path& file, const RectI& window) = 0;

private:
	std::shared_ptr<InferenceBackend> backend_{std::make_shared<PassthroughInferenceBackend>()};
	InferenceClip clip_;
};

OFXGRIP_NAMESPACE_END
