// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Inference.hpp
	@brief The features that render a frame through a model, and that let a model make a whole movie file.

	Introduced in OfxGrip 0.5.0.

		void setup(EffectDescriptor& d) override { inference_ = &d.add<Inference>(paths); }
		Error preRender(PreRender& pre) const override
		{
			Inference::request(pre, kInput, *model_);
			return Error::none();
		}
		Error render(const RenderFrame& frame) const override
		{
			return inference_->render(frame, {.backend = model_, .source = kInput, .parameters = {{"strength", Value(frame.value(strength_))}}});
		}

	A model reads and writes premultiplied 32-bit float RGBA on the CPU, y up. An effect with this feature
	therefore declares no GPU. OfxGrip's `InferencePass` says how a frame is cached and run.

	OpenFX has no key for a cached frame that an effect can add to. A host that kept a frame while the model
	loaded shows it until something asks for the frame again.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/EffectFeature.hpp>
#include <ofxgrip/adapters/aegrip/RenderFrame.hpp>
#include <ofxgrip/adapters/aegrip/features/PerInstance.hpp>
#include <ofxgrip/ofx/archetypes/InferenceClip.hpp>
#include <ofxgrip/ofx/archetypes/InferencePass.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

using ofxgrip::InferenceClip;
using ofxgrip::InferenceClipState;
using ofxgrip::InferencePass;

/*! One frame for a model. */
struct InferenceFrame {
	std::shared_ptr<InferenceBackend> backend{};
	/*! The layer the model reads, or none for a model that makes the image from values. */
	std::optional<LayerRequest> source{};
	std::map<std::string, Value> parameters{};
	/*! Further inputs. */
	std::map<std::string, InferenceItem> inputs{};
	/*! The input the source goes under. */
	std::string inputName{"image"};
	/*! The output the frame is read from. */
	std::string outputName{"image"};
};

/*! What an `Inference` keeps. */
struct InferenceSettings {
	bool cachesFrames{true};
	/*! The most bytes on disk. 0 keeps none there. */
	std::uint64_t diskCacheLimit{0};
};

/*! The feature for a model that works a frame at a time. */
class Inference final : public EffectFeature {
public:
	explicit Inference(std::shared_ptr<PathService> paths, InferenceSettings settings = {});

	void setup(EffectDescriptor& descriptor) override { descriptor.mixesDependencies = true; }
	void teardown() override { passes_.clear(); }
	Error sequenceCreated(Instance& instance) const override { return started(instance); }
	Error sequenceRestored(Instance& instance) const override { return started(instance); }
	void sequenceDestroyed(const Instance& instance) const override { passes_.ended(instance.id()); }
	void sequenceRenamed(const std::string& from, const Instance& instance) const override { passes_.renamed(from, instance.id()); }

	/*! Requests all of the input layer, which a model needs, and states it as the result. */
	static LayerExtent request(PreRender& pre, LayerRequest name);
	/*! The same with a call to `dependsOn`. */
	static LayerExtent request(PreRender& pre, LayerRequest name, const InferenceBackend& backend);
	/*! AEGrip ties the frame to whether the backend is ready. OpenFX has no such key, so this changes
	    nothing (`PreRender::dependsOn`). */
	static void dependsOn(PreRender& pre, const InferenceBackend& backend);
	/*! Renders a frame through a model. While the backend is not ready the frame shows its source, or stays
	    transparent without one, so a timeline stays usable while a model loads. */
	Error render(const RenderFrame& frame, InferenceFrame asked) const;
	/*! The pass of an applied effect. */
	std::shared_ptr<InferencePass> pass(const std::string& instanceId) const;

private:
	Error started(const Instance& instance) const
	{
		passes_.started(instance.id());
		return Error::none();
	}
	std::shared_ptr<PathService> paths_;
	InferenceSettings settings_;
	mutable PerInstance<InferencePass> passes_;
};

/*! The feature for a model that makes one movie file from the whole effect. The effect draws the file's
    frames itself:

		clips_->begin(change, model_, [&] { return requestOf(change); });            // paramChanged, at a click
		const std::filesystem::path& file = GeneratedClips::file(frame.snapshot());  // render, empty before

    The clip is OfxGrip's `InferenceClip`, saved with the instance. A run ends outside every action, so its
    path enters the project at the next render, change, or save. The clip does not follow undo. A host shows
    a frame it has cached until something asks for the frame again. */
class GeneratedClips final : public EffectFeature {
public:
	/*! Runs on the thread that moved the state, with the applied effect's identifier. */
	using Observer = std::function<void(const std::string& instanceId, InferenceClipState state)>;
	explicit GeneratedClips(Observer observer = {});
	~GeneratedClips() override;

	void setup(EffectDescriptor& descriptor) override;
	Error preRender(PreRender& pre) const override;

	/*! Starts a run and drops the clip there was. `request` runs at once, and not for a backend that is not
	    ready. */
	Error begin(ParamChange& change, const std::shared_ptr<InferenceBackend>& backend, const std::function<InferenceRequest()>& request, std::string outputName = "video") const;
	Error cancel(ParamChange& change) const;
	Error reset(ParamChange& change) const;
	/*! The run of an applied effect. Null for an identifier that none has. */
	std::shared_ptr<InferenceClip> clip(const std::string& instanceId) const;
	/*! The file a render shows, or an empty path. */
	static const std::filesystem::path& file(const RenderSnapshot& snapshot);

private:
	class Keeper;
	struct Applied;
	Observer observer_;
	std::unique_ptr<Applied> applied_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
