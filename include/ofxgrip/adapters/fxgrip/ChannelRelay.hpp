// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ChannelRelay.hpp
	@brief The extension that links an instance with a companion process through the instance
	       channel: its record, its heartbeat, its inbox, its outbox, and its link status.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripWorkflowRelay`. The relay registers the
	instance in the `ChannelMailbox` when it loads and refreshes the record on a heartbeat
	thread. The thread touches files only: it never calls the host. OpenFX allows parameter
	writes only inside certain host callbacks, so the relay applies inbox presets on the host's
	thread during `InstanceChanged` and `SyncPrivateData`, and when the effect calls
	`processInbox` from such a callback. A preset waiting between callbacks counts in
	`pendingCount`. The link status is the capability indicator a Status parameter shows.

	With `channelPickup`, a waiting preset does not wait for a callback. The relay's thread looks at
	the inbox folder about once a second, and the preset applies on the thread the plug-in's windows
	belong to (`postToWindowThread`), inside an edit block and outside any action, as an edit in the
	plug-in's window does. Resolve accepts such a write on its Edit and Color pages, shows it at the
	next move of the playhead, and has no undo step for it (Q-RESOLVE-047). It is off by default,
	because it changes an instance while the user does something else. Where the platform has no window
	(Linux), presets keep waiting for a callback.

	The manifest property `channel` (default false) loads the relay. Further properties:

	- `channelApplyOnReceive` (default true) → presets apply on the callbacks above.
	- `channelHeartbeat` (seconds, default 15; 0 stops the thread) → the refresh interval.
	- `channelKeyframes` (default true) → an apply writes the keys a preset carries.
	- `channelUndo` (default true) → each apply is one edit scope, so one undo step.
	- `channelStatus` (a parameter key) → the String or Status parameter that shows the status.
	- `channelPickup` (default false) → waiting presets apply without a callback. It needs
	  `channelApplyOnReceive`.
	- `channelBroadcastLifetime` (seconds, default one day; 0 leaves removal to the sender) → how long
	  a message for every instance stays in the inbox.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/adapters/fxgrip/Extension.hpp>
#include <ofxgrip/core/InstanceChannel.hpp>
#include <ofxgrip/adapters/fxgrip/MetaManager.hpp>
#include <ofxgrip/adapters/fxgrip/Preset.hpp>
#include <ofxgrip/adapters/fxgrip/Presets.hpp>

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! Reads the preset a channel message carries. A payload that is no preset is an error and leaves
    `out` alone. A sender puts a preset in with `Preset::toPlist`. Introduced in OfxGrip 0.5.0. */
Error channelPreset(const ChannelMessage& message, Preset& out);

/*! How far the link to a companion reaches. */
enum class ChannelLinkStatus : std::uint8_t {
	Unavailable = 0,  /*!< No mailbox, or its folder cannot be written. */
	Idle,             /*!< The mailbox works; no companion refreshed its presence recently. */
	Connected,        /*!< A companion refreshed its presence within the presence window. */
};

/*! The relay's settings. */
struct ChannelSettings {
	bool applyOnReceive{true};
	double heartbeatInterval{15.0};  /*!< Seconds; 0 runs no heartbeat thread. */
	double presenceWindow{45.0};     /*!< Seconds within which a companion counts as connected. */
	bool keyframes{true};
	bool undo{true};
	std::string statusKey;           /*!< The key of the parameter that shows the status; empty for none. */
	bool pickup{false};              /*!< Waiting presets apply without a callback. */
	double pickupInterval{1.0};      /*!< Seconds between two looks at the inbox folder with `pickup`. */
	double broadcastLifetime{86400}; /*!< Seconds a message for every instance stays; 0 leaves removal to the sender. */

	/*! The settings the manifest's `channel*` properties give. The presence window is three
	    heartbeats, or 45 seconds without a heartbeat. */
	static ChannelSettings fromManifest(const EffectManifest& manifest);
};

/*! The relay. */
class ChannelRelayExtension final : public Extension {
public:
	/*! `mailbox` may be null, which leaves the link unavailable. `meta` is the instance's meta
	    manager, or null. */
	explicit ChannelRelayExtension(std::shared_ptr<ChannelMailbox> mailbox, ChannelSettings settings = {}, MetaManager* meta = nullptr);
	~ChannelRelayExtension() override;
	ChannelRelayExtension(const ChannelRelayExtension&) = delete;
	ChannelRelayExtension& operator=(const ChannelRelayExtension&) = delete;

	std::string name() const override { return "ChannelRelay"; }
	std::vector<EventId> interests() const override;
	int priority(EventId id) const override;
	void handle(Event& event) override;
	/*! Writes the instance record and starts the heartbeat. */
	bool load(EffectHost& host, int index) override;

	ChannelMailbox* mailbox() const noexcept { return mailbox_.get(); }
	const ChannelSettings& settings() const noexcept { return settings_; }
	/*! The record as last written. */
	ChannelInstanceRecord record() const;
	ChannelLinkStatus status() const noexcept { return status_.load(); }
	/*! The status as a sentence for a Status parameter. */
	std::string statusText() const;
	/*! The inbox presets for this instance that have not applied, as of the last heartbeat or
	    inbox pass. */
	std::size_t pendingCount() const noexcept { return pending_.load(); }
	/*! Whether the relay's thread runs, for the heartbeat or for the pickup. */
	bool heartbeatRunning() const noexcept { return thread_.joinable(); }

	/*! Vets each inbox message before it applies. Returning false leaves it for a later pass.
	    Null applies every message. */
	std::function<bool(const ChannelMessage&)> filter;

	/*! Applies the waiting inbox presets, oldest first, at the current time. Call it on the
	    host's thread from a callback that allows parameter writes, or outside any action on the
	    thread windows belong to. Outside an action the presets always apply inside an edit block,
	    and they keep waiting when the host opens none. A message addressed to this
	    instance is removed after it applies. A message for every instance stays for the other
	    instances, and this instance applies it once. Returns the count applied. */
	std::size_t processInbox();
	/*! Captures the instance and publishes the preset to the outbox. */
	Error publishCapture(std::string_view name, bool keyframes, ChannelMessage* out = nullptr);
	/*! Refreshes the record, removes records stale for four presence windows, and recomputes
	    the status and the pending count. The heartbeat thread calls it; any thread may. */
	void heartbeat();
	/*! Recomputes the status from the mailbox. */
	ChannelLinkStatus refreshStatus();
	/*! Stops the heartbeat and removes the record. The relay does nothing further. */
	void stop();

private:
	/*! Outlives the relay, so work posted to the window thread can find it gone. */
	struct Pickup {
		std::recursive_mutex mutex;
		ChannelRelayExtension* relay{nullptr};
		std::atomic<bool> posted{false};
	};

	void run();
	void startHeartbeat();
	bool picksUp() const noexcept { return settings_.pickup && settings_.applyOnReceive; }
	/*! Posts a pickup when the inbox folder changed or an earlier pickup could not run. The relay's
	    thread calls it. */
	void checkInbox();
	void postPickup();
	/*! Runs on the window thread. */
	void pickUp();
	void prepareWindowThread();
	void refreshTimeline();
	void writeStatusParameter();
	/*! One inbox message with the preset it carries. */
	struct WaitingPreset {
		ChannelMessage message;
		Preset preset;
	};
	/*! The inbox messages for an instance whose payload reads as a preset, oldest first. */
	std::vector<WaitingPreset> waitingPresets(const ChannelInstanceRecord& self) const;
	std::size_t countPending(const std::vector<WaitingPreset>& waiting) const;
	bool alreadyHandled(const ChannelMessage& message) const;
	/*! A message for every instance that waits when this one loads is for the instances that predate
	    it. Applying it would overwrite the values of a new or reopened instance. */
	void leaveEarlierBroadcasts();

	std::shared_ptr<ChannelMailbox> mailbox_;
	ChannelSettings settings_;
	MetaManager* meta_;
	std::unique_ptr<PresetManager> presets_;

	mutable std::mutex recordMutex_;
	ChannelInstanceRecord record_;
	bool registered_{false};
	std::set<std::string> handledBroadcasts_;

	std::atomic<ChannelLinkStatus> status_{ChannelLinkStatus::Unavailable};
	std::atomic<std::size_t> pending_{0};
	std::atomic<bool> processing_{false};
	std::string writtenStatus_;
	ParameterId statusId_{kParameterIdNone};

	std::shared_ptr<Pickup> pickup_;
	/*! The instance is complete. Creation can run on another thread than the pickup. */
	std::atomic<bool> added_{false};
	std::atomic<bool> retryPickup_{false};
	std::atomic<bool> windowThreadReady_{false};
	/*! The state of the inbox folder at the last look. Only the relay's thread uses it. */
	std::filesystem::file_time_type inboxSeen_{};
	/*! The log has a line about the refused pickup. Only the relay's thread uses it. */
	bool refusalLogged_{false};

	std::mutex threadMutex_;
	std::condition_variable wake_;
	bool stopping_{false};
	std::thread thread_;
};

OFXGRIP_FXGRIP_NAMESPACE_END
