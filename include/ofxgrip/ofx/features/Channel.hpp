// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Channel.hpp
	@brief The feature that links a native effect to a companion app through a folder both can reach.

	Introduced in OfxGrip 0.5.0. A companion leaves messages in the plug-in's inbox (`ChannelMailbox`), for
	one instance or for all of them. OpenFX takes a parameter write in certain actions only, so a message
	waits for the next change of the instance or the next save. The companion can cause a change through the
	hidden integer `ofxgrip_channel`, which `ChannelNudge.hpp` does in Resolve.

	@code
	channel_ = &context.add<ofxgrip::Channel>([this](ofxgrip::ImageEffect&, const ofxgrip::ChannelMessage& message) {
	    return take(message.payload);
	});
	@endcode

	The channel writes a record of each instance that a companion can list, and refreshes it on a thread of
	its own. The thread calls no host function.
*/
#pragma once

#include <ofxgrip/core/InstanceChannel.hpp>
#include <ofxgrip/ofx/components/Component.hpp>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! What the channel does. */
struct ChannelOptions {
	/*! The name of the plug-in's inbox. Empty takes the plug-in's identifier. */
	std::string uuid{};
	/*! The plug-in's version in the record. */
	std::string version{};
	double heartbeatInterval{15.0};  /*!< Seconds between two refreshes of the record. 0 makes none. */
	double presenceWindow{45.0};     /*!< Seconds within which a companion counts as connected. */
	double broadcastLifetime{86400}; /*!< Seconds a message for every instance stays. 0 leaves its removal to the sender. */
	/*! Seconds between two looks at the inbox for messages to take at once, on the thread windows belong to
	    and outside any action. 0 waits for the next action. A host can refuse such a write or leave it out
	    of a save (Q-RESOLVE-047). */
	double pickupInterval{0};
	/*! Null takes the folder every OfxGrip plug-in of the user shares. */
	std::shared_ptr<const ChannelMailbox> mailbox{};
};

/*! The feature. */
class Channel final : public Component {
public:
	/*! Takes a message while the host accepts writes, which are one undo step. An error is logged, and the
	    message counts as taken. */
	using Receive = std::function<Error(ImageEffect& effect, const ChannelMessage& message)>;

	explicit Channel(Receive receive, ChannelOptions options = {});
	~Channel() override;

	int priority() const noexcept override;
	void describe(ContextDescriptor& context) override;
	Error created(ImageEffect& effect) override;
	void destroyed(ImageEffect& effect) noexcept override;
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override;
	Error syncPrivateData(ImageEffect& effect) override;

	/*! Chooses the messages the instance takes. False leaves one for later. Set it while the context is
	    described. */
	std::function<bool(const ChannelMessage& message)> filter;

	/*! Gives the waiting messages to the receiver, the oldest first. Returns how many it took. Call it on
	    the host's thread, where a parameter write is allowed. */
	std::size_t receive();
	/*! Publishes a payload to the companion. Any thread may. */
	Error publish(const PlistValue& payload, std::string_view name, ChannelMessage* out = nullptr) const;

	ChannelLinkStatus status() const;
	/*! The status as a sentence for the user. */
	std::string statusText() const;
	/*! The messages that wait, as of the last heartbeat or the last `receive`. */
	std::size_t pendingCount() const noexcept { return pending_.load(); }
	/*! The instance's record as last written. Empty outside an instance's life. */
	ChannelInstanceRecord record() const;
	/*! Refreshes the record, counts the waiting messages, and removes what is stale. The thread calls it.
	    Any thread may. */
	void heartbeat();

private:
	/*! Outlives the channel, so work posted to the window thread can find it gone. */
	struct Pickup {
		std::recursive_mutex mutex;
		Channel* channel{nullptr};
		std::atomic<bool> posted{false};
	};

	bool write();
	void refreshTimeline(ImageEffect& effect);
	std::vector<ChannelMessage> waiting() const;
	void run();
	void checkInbox();
	void pickUp();
	void stop() noexcept;

	Receive receive_;
	ChannelOptions options_;
	std::shared_ptr<const ChannelMailbox> mailbox_;
	ImageEffect* effect_{nullptr};

	mutable std::mutex recordMutex_;
	ChannelInstanceRecord record_;
	/*! The messages for every instance that this one took or leaves alone. */
	std::set<std::string> handled_;
	bool written_{false};
	bool ended_{true};

	std::atomic<std::size_t> pending_{0};
	std::atomic<bool> receiving_{false};
	std::atomic<bool> retryPickup_{false};
	std::shared_ptr<Pickup> pickup_;
	/*! The state of the inbox folder at the last look. Only the thread uses it. */
	std::filesystem::file_time_type inboxSeen_{};

	std::mutex threadMutex_;
	std::condition_variable wake_;
	bool stopping_{false};
	std::thread thread_;
};

OFXGRIP_NAMESPACE_END
