// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Channel.hpp
	@brief Links the applied effects with a companion application through the instance channel.

	Introduced in OfxGrip 0.5.0. It does for this adapter what `ChannelRelay` does for the FxGrip one. The
	mailbox (`InstanceChannel.hpp`) is a folder that the effects and the companion share:

	- Each applied effect has a record there, which one thread of the process refreshes. The thread touches
	  files only and never calls the host.
	- A companion leaves messages for one effect or for all. A host takes a change of a parameter only while
	  it reports one, so a message waits for the user's next change of the effect. `pendingCount` tells how
	  many wait.
	- A companion that can write a parameter wakes an effect at once. It changes the hidden integer
	  `ofxgrip_channel` (`ChannelNudge.hpp` makes such a script for DaVinci Resolve), and the effect takes its
	  messages.
	- An effect publishes to the outbox with `publish`.

	A record names the host and the timeline once an action that knows them has run. A message for every
	effect stays in the inbox for the others, and an effect receives it once. An effect that starts leaves
	such messages alone when they are older than itself.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/EffectFeature.hpp>
#include <ofxgrip/adapters/aegrip/features/PerInstance.hpp>
#include <ofxgrip/core/InstanceChannel.hpp>
#include <ofxgrip/core/Services.hpp>

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

using ofxgrip::ChannelInstanceRecord;
using ofxgrip::ChannelMailbox;
using ofxgrip::ChannelMessage;
using ofxgrip::PlistValue;

/*! How far the link to a companion reaches. */
enum class ChannelLinkStatus : std::uint8_t {
	Unavailable = 0,  /*!< The folder cannot be written. */
	Idle,             /*!< The channel works, and no companion refreshed its presence recently. */
	Connected,        /*!< A companion refreshed its presence within the presence window. */
};

/*! What the channel does. */
struct ChannelSettings {
	/*! Gives waiting messages to the receiver at each change by the user. Without it, the effect calls
	    `receive`. */
	bool receivesOnChange{true};
	double heartbeatInterval{15.0};  /*!< Seconds. 0 runs no thread. */
	double presenceWindow{45.0};     /*!< Seconds within which a companion counts as connected. */
	double broadcastLifetime{86400}; /*!< Seconds a message for every effect stays. 0 leaves its removal to the sender. */
};

/*! Who the effects of this plug-in are to a companion. */
struct ChannelIdentity {
	std::string uuid{};  /*!< The inbox a companion writes to. Empty takes `id`. */
	std::string id{};
	std::string name{};
	std::string version{};
};

/*! The feature. */
class Channel final : public EffectFeature {
public:
	/*! Takes a message while the host accepts writes. An error is logged, and the message counts
	    as received. */
	using Receive = std::function<Error(const ChannelMessage& message, ParamChange& change)>;
	static constexpr int kPriority = kPriorityLast;

	/*! `mailbox` is null for no channel, and the link is then unavailable. */
	Channel(ChannelIdentity identity, std::shared_ptr<const ChannelMailbox> mailbox, ChannelSettings settings = {}, Receive receive = {});
	~Channel() override;

	int priority() const noexcept override { return kPriority; }
	void setup(EffectDescriptor& descriptor) override;
	void teardown() override;
	Error sequenceCreated(Instance& instance) const override { return start(instance); }
	Error sequenceRestored(Instance& instance) const override { return start(instance); }
	void sequenceDestroyed(const Instance& instance) const override;
	void sequenceRenamed(const std::string& from, const Instance& instance) const override;
	Error paramChanged(ParamChange& change) const override;
	Error updateParamsUI(ParamAppearance& params, const Instance& instance) const override;

	/*! Chooses the messages an effect takes. False leaves one for later. Set it before the first effect
	    starts. */
	std::function<bool(const ChannelMessage& message)> filter;

	/*! Gives the waiting messages to a receiver, the oldest first. Returns how many it took. */
	std::size_t receive(ParamChange& change, const Receive& receive) const;
	/*! Publishes a payload to the companion. */
	Error publish(const std::string& instanceId, const PlistValue& payload, std::string_view name, ChannelMessage* out = nullptr) const;

	ChannelLinkStatus status() const;
	/*! The status as a sentence for the user. */
	std::string statusText() const;
	/*! The messages that wait for an effect, as of the last heartbeat or the last `receive`. */
	std::size_t pendingCount(const std::string& instanceId) const;
	/*! An effect's record as last written. Empty for an effect that did not start. */
	ChannelInstanceRecord record(const std::string& instanceId) const;
	/*! Refreshes the records, counts the waiting messages, and removes what is stale. The thread calls it.
	    Any thread may. */
	void heartbeat() const;
	bool heartbeatRunning() const;

private:
	struct Link;
	class Wake;
	Error start(const Instance& instance) const;
	std::shared_ptr<Link> linkOf(const std::string& instanceId) const;
	void note(const ParamReader& reader, const std::string& instanceId) const;
	void write(Link& link) const;
	std::vector<ChannelMessage> waiting(const Link& link) const;
	void startThread() const;
	/*! `ifIdle` keeps the thread while an effect has a link. */
	void stopThread(bool ifIdle = false) const;
	void run(const bool& stopping) const;

	ChannelIdentity identity_;
	std::shared_ptr<const ChannelMailbox> mailbox_;
	ChannelSettings settings_;
	Receive receive_;
	mutable PerInstance<Link> links_;
	mutable std::atomic<bool> unwritable_{false};

	/*! Guards the thread and its end. */
	mutable std::mutex threadMutex_;
	mutable std::condition_variable wake_;
	/*! The running thread's own, because the next one can start before it ends. */
	mutable std::shared_ptr<bool> stopping_;
	mutable std::thread thread_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
