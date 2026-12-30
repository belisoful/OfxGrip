// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  HostInstance.hpp
	@brief The host's side of one effect instance: its handles, its services, the phase each thread is
	       in, and the host rules every effect needs.

	Introduced in OfxGrip 0.5.0. Native effects and manifest-based effects both hold one.
*/
#pragma once

#include <ofxgrip/ofx/host/HostProfile.hpp>
#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/ofx/effect/RenderSnapshot.hpp>
#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/ofx/api/Actions.hpp>
#include <ofxgrip/ofx/api/PropertySet.hpp>
#include <ofxgrip/ofx/api/Suites.hpp>
#include <ofxgrip/ofx/api/Names.hpp>
#include <ofxgrip/ofx/effect/EffectLock.hpp>
#include <ofxgrip/ofx/effect/HostThreading.hpp>
#include <ofxgrip/ofx/effect/ProjectScale.hpp>

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

class InstanceState;

/*! When and how a frame is asked for. The scale is the effect's, after `canonicalScale`. */
struct RenderMoment {
	Time time{0};
	Point2D renderScale{1, 1};
	Field field{Field::None};
	RectI window{};
	bool draft{false};
	bool interactive{false};
	bool sequential{false};
	int view{0};
};

/*! Shows a file or a folder in the user's file browser, as `PathService::reveal` does. Introduced in
    OfxGrip 0.5.0. */
bool revealInFileBrowser(const std::filesystem::path& path);
/*! Opens a URL in the user's browser, as `PathService::openUrl` does. Introduced in OfxGrip 0.5.0. */
bool openInBrowser(std::string_view url);

class HostInstance {
public:
	HostInstance(const Suites& suites, const HostProfile& profile, std::string pluginId, LogService& log, OfxImageEffectHandle handle);
	~HostInstance();
	HostInstance(const HostInstance&) = delete;
	HostInstance& operator=(const HostInstance&) = delete;

	const Suites& suites() const noexcept { return suites_; }
	const HostProfile& profile() const noexcept { return profile_; }
	const std::string& pluginId() const noexcept { return pluginId_; }
	/*! The effect's label in its description. Introduced in OfxGrip 0.5.0. */
	const std::string& effectLabel() const noexcept { return effectLabel_; }
	void setEffectLabel(std::string label) { effectLabel_ = std::move(label); }
	OfxImageEffectHandle handle() const noexcept { return handle_; }
	/*! The instance's property set. */
	PropertySet properties() const;

	LogService& log() noexcept { return log_; }
	/*! The keyed blobs saved with the instance. */
	PersistenceService& state() noexcept;
	FeedbackService& feedback() noexcept { return *feedback_; }
	ThreadingService& threading() noexcept { return threading_; }
	TimeService& time() noexcept { return *time_; }
	PathService& paths() noexcept { return *paths_; }
	/*! The lock a render of an effect that is not fully safe holds. */
	EffectLock& effectLock() noexcept { return effectLock_; }

	/*! Fetches the parameter set. The other `bind` calls need it. */
	Error bindParameterSet();
	/*! Fetches the parameter OpenFX requires in a context, if the context has one. */
	void bindContextParameter(EffectKind context);
	/*! Fetches the input clips and the output clip. */
	void bindClips(const std::vector<std::string>& inputs);
	/*! Reads the state parameter. */
	void bindState();
	/*! Whether the host created the instance with a saved state, as it does for a project it opens
	    and for a copy. */
	bool restored() const noexcept { return restored_; }
	/*! A parameter's handle by its OpenFX name, or null. */
	OfxParamHandle findParameter(const std::string& name, PropertySet* properties = nullptr) const;

	/*! The phase of the calling thread. A host may call a main-thread action while render threads
	    are inside render actions, so the phase is tracked per thread. */
	static Phase threadPhase() noexcept { return threadPhase_; }
	static void setThreadPhase(Phase phase) noexcept { threadPhase_ = phase; }
	/*! Forgets the last message text sent (Q-RESOLVE-055). The load action calls it, because a new
	    host has shown nothing yet. */
	static void forgetLastMessage();
	/*! Sets the calling thread's phase and restores the previous one on scope exit. */
	class PhaseScope {
	public:
		explicit PhaseScope(Phase phase) noexcept : previous_(threadPhase_) { threadPhase_ = phase; }
		~PhaseScope() { threadPhase_ = previous_; }
		PhaseScope(const PhaseScope&) = delete;
		PhaseScope& operator=(const PhaseScope&) = delete;

	private:
		Phase previous_;
	};
	/*! Marks a parameter as being written by the calling thread until the scope ends. A host that
	    reports the plug-in's own write back inside `paramSetValue` (Q-RESOLVE-039) is recognized
	    through it. */
	class WriteScope {
	public:
		WriteScope(const HostInstance& host, ParameterId id) noexcept;
		~WriteScope();
		WriteScope(const WriteScope&) = delete;
		WriteScope& operator=(const WriteScope&) = delete;

	private:
		bool marked_{false};
	};
	/*! Keeps the time a change came with, for a host whose timeline suite does not tell the time
	    (Q-RESOLVE-067). Fusion's "no time" is dropped. Introduced in OfxGrip 0.5.0. */
	void setChangeTime(Time time) noexcept;
	/*! The time of the last change, or 0. Introduced in OfxGrip 0.5.0. */
	Time changeTime() const noexcept { return changeTime_.load(); }
	/*! Whether the calling thread is inside a host call that writes this instance's parameter. */
	bool isWriting(ParameterId id) const noexcept;
	/*! Whether the calling thread is inside a host call that writes any parameter of this
	    instance. */
	bool isWriting() const noexcept;
	/*! Whether a parameter write is legal now: the phase allows it, or an edit is open. Never during
	    a render, a geometry question, clip preferences, or destruction. */
	bool canWrite() const noexcept;
	/*! Opens and closes one undo step of parameter writes. `WrongPhase` where no edit makes a write
	    legal. */
	Error beginEdit(std::string_view name);
	Error endEdit();
	/*! Numbers the open edit, from its outermost scope. 0 where none is open. */
	std::uint64_t editSerial() const noexcept { return editDepth_.load() > 0 ? editSerial_.load() : 0; }

	OfxParamSetHandle paramSet() const noexcept { return paramSet_; }
	/*! The property set of the parameter set, invalid when the host has none. */
	PropertySet paramSetProperties() const;
	/*! Sets `OfxPropParamSetNeedsSyncing`, so the host sends `SyncPrivateData` before it next
	    saves or copies the instance.
	    @discussion The persistence service calls it each time the state changes outside instance
	    creation. A render or region action cannot write parameters, so state first stored there
	    waits for the sync. The host sets the property back to 0. The framework
	    never does, because a host that lacks the property syncs before every save. Where a request
	    before an instance's first render ends the host (Q-RESOLVE-045), it waits for that render. */
	void requestSync();
	/*! On a host that may lose the state the plug-in writes (Q-RESOLVE-042), asks for a sync that
	    writes it again: at the first action after each write, a limited number of times per state,
	    and whenever the host's copy went back to an older state or to none. It also makes the
	    request that waited for the first render. The dispatcher calls it at the start of each action
	    after creation. */
	void requestPendingSync(Action action);
	/*! The value of the parameter OpenFX requires in the instance's context, which the host
	    controls. Empty in a context without one, or when the host has no such parameter. */
	std::optional<double> contextParameter(Time time) const;
	bool isContextParameter(OfxParamHandle handle) const noexcept { return handle != nullptr && handle == contextParameter_; }

	OfxImageClipHandle clipHandle(std::string_view name) const noexcept;
	PropertySet clipProperties(std::string_view name) const;

	/*! The Resolve page the instance was created on, or empty. */
	const std::string& resolvePage() const noexcept { return resolvePage_; }
	void setResolvePage(std::string page) { resolvePage_ = std::move(page); }
	/*! The factor from the host's canonical coordinates to the effect's, 1 or more.
	    @discussion Q-RESOLVE-041: on Resolve's Edit and Color pages a reduced playback
	    resolution shrinks the project and keeps the render scale at 1. The instance keeps the
	    largest project size of the current shape it has seen, in its state, as the reference.
	    A timeline size a companion states in the channel (`ChannelTimelineSize`) replaces the
	    reference when it has the current shape and is no smaller than the stated project, so a
	    statement corrects an instance created at a reduced resolution and a timeline made
	    smaller.
	    The factor is the reference width over the current width. The adapter multiplies the
	    host's canonical values by it and divides the render scale by it, so the effect sees the
	    reference project at a reduced render scale. Each call reads the project size and
	    updates the reference. */
	double canonicalScale();
	/*! Forgets the reference of `canonicalScale`, in memory and in the state. Returns false on a
	    host without Q-RESOLVE-041. */
	bool resetProjectReference();
	/*! The project size and offset the host states, before `canonicalScale`. */
	Point2D projectSize() const;
	Point2D projectOffset() const;

	/*! What a snapshot says about a frame. `colourspace` stays empty. */
	RenderInfo renderInfo(const RenderMoment& moment, EffectKind context, const std::vector<std::string>& inputs);
	/*! The host's colourspace name for the output clip, or for the first input clip that states
	    one. A name that refers to another clip (`OfxColourspace_<clip>`) resolves to that clip's
	    name. */
	std::string colourspace(const std::vector<std::string>& inputs) const;

	/*! Logs `message` at the info level the first time the instance sees it. */
	void logOnce(const std::string& message);
	/*! Records a render on an API. True for the instance's first render on that API. Safe on
	    concurrent render threads. */
	bool firstRenderOn(GpuApi api) noexcept
	{
		const std::uint32_t bit = 1u << static_cast<unsigned>(api);
		return (renderApis_.fetch_or(bit) & bit) == 0;
	}

	/*! Expires when the instance is destroyed. A host may destroy an effect before its overlay. */
	std::weak_ptr<const void> lifetime() const noexcept { return life_; }

private:
	friend class InstanceState;
	/*! Whether the host may lose the state the plug-in writes (Q-RESOLVE-042). */
	bool losesStateWrites() const noexcept;
	Suites suites_;
	const HostProfile& profile_;
	std::string pluginId_;
	LogService& log_;
	OfxImageEffectHandle handle_;
	OfxParamSetHandle paramSet_{nullptr};
	OfxParamHandle contextParameter_{nullptr};
	static thread_local Phase threadPhase_;
	std::atomic<Time> changeTime_{0.0};
	std::atomic<int> editDepth_{0};
	std::atomic<std::uint64_t> editSerial_{0};
	std::atomic<bool> repeatSync_{false};
	std::atomic<bool> rendered_{false};
	std::atomic<bool> syncAtRender_{false};
	std::map<std::string, OfxImageClipHandle> clips_;
	std::string resolvePage_;
	std::string effectLabel_;
	std::atomic<std::uint32_t> renderApis_{0};
	std::mutex noticeMutex_;
	std::set<std::string> notices_;
	ProjectScale projectScale_;
	HostThreading threading_;
	EffectLock effectLock_;
	std::unique_ptr<InstanceState> state_;
	bool restored_{false};
	std::unique_ptr<FeedbackService> feedback_;
	std::unique_ptr<TimeService> time_;
	std::unique_ptr<PathService> paths_;
	std::shared_ptr<const void> life_{std::make_shared<char>()};
};

OFXGRIP_NAMESPACE_END
