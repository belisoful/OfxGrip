// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InferenceClip.hpp
	@brief A movie file a model generates: the run that makes it, and its state.

	Introduced in OfxGrip 0.5.0. A run takes seconds to minutes and has a thread of its own.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Inference.hpp>
#include <ofxgrip/core/Value.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

enum class InferenceClipState : std::uint8_t {
	Idle = 0,
	Generating,
	Ready,
	Failed,
};

class InferenceClip {
public:
	/*! Runs on the thread that moved the state: the caller's for `begin`, `cancel`, and `reset`, and
	    the run's when it ends. */
	using Observer = std::function<void(InferenceClipState state)>;
	explicit InferenceClip(Observer observer = {}) : observer_(std::move(observer)) {}
	/*! Waits for a run, and ignores its result. */
	~InferenceClip();
	InferenceClip(const InferenceClip&) = delete;
	InferenceClip& operator=(const InferenceClip&) = delete;

	InferenceClipState state() const;
	/*! 1 once the clip is ready, and -1 before. */
	double progress() const;
	/*! The clip, or empty while it is not ready. */
	std::filesystem::path path() const;
	/*! Why the last run failed, or none. */
	Error error() const;

	/*! Starts a run. Does nothing while one goes on. A backend that is not ready fails it, and
	    `request` is then not called. The clip is the result's `outputName`: a path or a `file://`
	    URL. */
	void begin(const std::shared_ptr<InferenceBackend>& backend, const std::function<InferenceRequest()>& request, std::string outputName);
	/*! Returns a run to idle. Its result is ignored when it comes. */
	void cancel();
	/*! Returns to idle and forgets the clip. */
	void reset();

private:
	void moveTo(InferenceClipState state, double progress, std::filesystem::path clip, Error error);
	void finish(std::uint64_t token, const std::string& outputName, const Error& error, const InferenceResult& result);
	Observer observer_;
	mutable std::mutex mutex_;
	InferenceClipState state_{InferenceClipState::Idle};
	double progress_{-1};
	std::filesystem::path clip_;
	Error error_;
	std::uint64_t token_{0};
	InferenceRunner runner_;
};

/*! The file a clip output names: a path, or a `file://` URL with its percent escapes decoded. Empty
    for anything else. */
std::filesystem::path clipPathFromOutput(const Value& output);

OFXGRIP_NAMESPACE_END
