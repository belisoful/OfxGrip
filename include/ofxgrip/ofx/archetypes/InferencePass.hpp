// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InferencePass.hpp
	@brief What an instance needs to run a model over its frames: the backend, the thread it runs on,
	       and the outputs kept in memory and on disk.

	Introduced in OfxGrip 0.5.0. The inference archetypes stand on it.

	- A frame's output comes from the memory cache, from the disk tier, or from a run.
	- An output stands for the pixels it was made from. A host can change the source of a frame and
	  send nothing but the new pixels, so each render compares them.
	- A run is on the pass's thread. The render waits and polls the host's abort. An aborted render
	  returns at once, and its run still finishes into the cache.
	- The disk tier is off by default. It pays for a model that takes seconds per frame, because each
	  lookup takes a SHA-256 of the source.
*/
#pragma once

#include <ofxgrip/core/Inference.hpp>
#include <ofxgrip/core/InferenceDiskCache.hpp>
#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/ofx/effect/RenderFrame.hpp>

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

class InferencePass {
public:
	explicit InferencePass(std::shared_ptr<InferenceBackend> backend = std::make_shared<PassthroughInferenceBackend>()) : backend_(std::move(backend)) {}

	/*! The backend is never null. */
	void setBackend(std::shared_ptr<InferenceBackend> backend);
	std::shared_ptr<InferenceBackend> backend() const;
	/*! Whether a frame's output is kept for the next render of that frame. */
	/*! A render that already runs keeps the value it began with. */
	void setCacheEnabled(bool enabled) noexcept { cacheEnabled_ = enabled; }
	bool cacheEnabled() const noexcept { return cacheEnabled_; }
	InferenceCache& cache() noexcept { return cache_; }
	/*! The most bytes the disk tier keeps. Zero turns it off. The first render after another limit
	    opens the folder `inference` in the plug-in's cache folder, which every instance shares. */
	void setDiskCacheLimit(std::uint64_t bytes);
	std::uint64_t diskCacheLimit() const;
	/*! Sets a disk tier in a folder of the effect's choosing. Null turns it off. */
	void setDiskCache(std::shared_ptr<InferenceDiskCache> cache);
	/*! Null while the tier is off or no render has opened it. */
	std::shared_ptr<InferenceDiskCache> diskCache() const;

	/*! Fills the inputs of a request. */
	using Builder = std::function<Error(InferenceRequest& request)>;
	struct Run {
		std::shared_ptr<InferenceBackend> backend;
		/*! The part of the output to write. */
		RectI window;
		/*! What the output depends on beyond the frame's time and its source (`signature`). Another
		    signature drops every frame in memory. */
		std::string signature;
		/*! The image the model reads. An output serves only renders whose source has the same pixels.
		    Without pixels, the time and the signature alone name the output. */
		ImageView source;
		std::map<std::string, Value> parameters;
		/*! The result the output is read from. */
		std::string outputName{"image"};
		/*! Runs when no stored output serves the render. */
		Builder build;
	};
	Error render(RenderFrame& frame, Run run, LogService& log, PathService& paths);

	/*! The backend's identifier, the render scale, the transition, the source time, and the
	    parameters. */
	static std::string signature(const RenderSnapshot& snapshot, const InferenceBackend& backend, const std::map<std::string, Value>& parameters);
	/*! A digest of a value for a signature. Two values that differ at all have two texts, which
	    `Value::toString` does not promise. */
	static std::string exactText(const Value& value);
	/*! Inputs as text for a signature: a value as its exact text, an image by a digest of its pixels. */
	static std::string inputsSignature(const std::map<std::string, InferenceItem>& inputs);
	/*! A builder that copies an image into a request. The image outlives the call of `render`. */
	static Builder copying(const ImageView& source, std::string inputName);
	/*! Whether an input has pixels a model can read. */
	static bool readable(const InputImage* image) noexcept;
	/*! The part of the output a render writes. */
	static RectI window(const RenderFrame& frame) noexcept;
	/*! Clears the part of the output. */
	static Error clear(RenderFrame& frame, const RectI& window);

private:
	std::shared_ptr<InferenceDiskCache> diskTier(PathService& paths);
	mutable std::mutex mutex_;
	std::shared_ptr<InferenceBackend> backend_;
	std::atomic<bool> cacheEnabled_{true};
	std::uint64_t diskLimit_{0};
	std::shared_ptr<InferenceDiskCache> disk_;
	InferenceCache cache_;
	// Last, so its thread ends before the cache it writes to.
	InferenceRunner runner_;
};

OFXGRIP_NAMESPACE_END
