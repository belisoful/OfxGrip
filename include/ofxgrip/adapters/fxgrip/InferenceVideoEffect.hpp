// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InferenceVideoEffect.hpp
	@brief The effect base whose model generates a whole clip, and its generator counterpart.

	Introduced in OfxGrip 0.5.0. These are FxGrip's `FxGripMLVideoEffect` and
	`FxGripMLVideoGenerator` on OpenFX. A generated clip is not a per-frame function: the model
	runs once, for seconds to minutes, and writes a movie file. The base owns that lifecycle.

	- `beginGeneration` builds the request from `generationInputs` and `generationParameters`
	  and runs the backend on the effect's generation thread. The state moves Idle → Generating
	  → Ready or Failed, and `onGenerationStateChanged` runs on each move.
	- The clip is the result's `videoOutputName` output: a file path, or a `file://` URL.
	- While the clip is not ready, a render calls `renderWithoutClip`. The effect draws its
	  source unchanged; the generator draws its placeholder.
	- Once the clip is ready, a render calls `renderFromClip`, which a subclass implements by
	  decoding the clip's frame. A frame that fails falls back to `renderWithoutClip`.

	The clip's path is saved with the instance. A reopened instance starts out Ready, before
	`onCreate` runs and without a call of `onGenerationStateChanged`. The file stays where the
	backend wrote it.

	The per-frame cache is off: the clip is the cache. Begin, cancel, and reset run on the
	host's thread, inside an action, so the inputs can read parameters.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/adapters/fxgrip/InferenceEffect.hpp>
#include <ofxgrip/ofx/archetypes/InferenceClip.hpp>

#include <cstdint>
#include <filesystem>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The lifecycle of a generated clip. Introduced in OfxGrip 0.5.0. */
using InferenceVideoState = ofxgrip::InferenceClipState;
using ofxgrip::clipPathFromOutput;

/*! The clip-generating effect. Introduced in OfxGrip 0.5.0. */
class InferenceVideoEffect : public InferenceEffect {
public:
	InferenceVideoEffect();
	/*! Waits for a generation in progress, then ignores its result. A subclass whose
	    `onGenerationStateChanged` reads its own members calls `cancelGeneration` in its own
	    destructor, so no late result reaches the hook while the subclass is destroyed. */
	~InferenceVideoEffect() override;

	Error render(RenderContext& context) override;

	InferenceVideoState generationState() const { return clip_.state(); }
	/*! 0 to 1, or -1 while unknown. A finished generation reads 1. */
	double generationProgress() const { return clip_.progress(); }
	/*! The clip once the state is Ready, otherwise empty. */
	std::filesystem::path generatedClip() const { return clip_.path(); }
	/*! The failure once the state is Failed, otherwise none. */
	Error generationError() const { return clip_.error(); }

	/*! The result output the clip is read from. Default `video`. */
	virtual std::string videoOutputName() const { return "video"; }
	/*! The named inputs of a generation (a prompt, a reference image). Default: none. */
	virtual std::map<std::string, InferenceItem> generationInputs(Time time);
	/*! The scalar controls of a generation. Default: none. */
	virtual std::map<std::string, Value> generationParameters(Time time);

	/*! Starts a generation. Does nothing while one runs. A backend that is not ready fails the
	    generation without running it. */
	void beginGeneration(Time time);
	/*! Returns a running generation to Idle; its result is ignored when it arrives. */
	void cancelGeneration() { clip_.cancel(); }
	/*! Returns to Idle and forgets the clip. */
	void resetGeneration() { clip_.reset(); }

protected:
	void prepareContext(ContextDescriptor& context) override;
	/*! Runs on the thread that moved the state: the host's thread for begin, cancel, and reset,
	    and the generation thread when a run ends. Default: nothing. */
	virtual void onGenerationStateChanged(InferenceVideoState state);
	/*! Draws a frame from the clip. Default: fails with `Unsupported`. */
	virtual Error renderFromClip(RenderContext& context, const std::filesystem::path& clip, const RectI& window);
	/*! Draws a frame while the clip is not ready. Default: the source unchanged, or a clear
	    window without a source. */
	virtual Error renderWithoutClip(RenderContext& context, const RectI& window);

private:
	InferenceClip clip_;
};

/*! The clip-generating generator: no source, a placeholder until the clip is ready.
    Introduced in OfxGrip 0.5.0. */
class InferenceVideoGenerator : public InferenceVideoEffect {
public:
	/*! Draws the frame while no clip frame is available. Default: clears `window`. */
	virtual Error writePlaceholder(RenderContext& context, const RectI& window);

protected:
	Error renderWithoutClip(RenderContext& context, const RectI& window) override { return writePlaceholder(context, window); }
};

OFXGRIP_FXGRIP_NAMESPACE_END
