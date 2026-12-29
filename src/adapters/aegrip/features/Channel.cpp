// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/features/Channel.hpp>

#include "../EffectAdapter.hpp"

#include <ofxgrip/adapters/aegrip/SystemServices.hpp>
#include <ofxgrip/core/PathText.hpp>
#include <ofxgrip/ofx/effect/FrameworkParams.hpp>

#include <algorithm>
#include <chrono>
#include <exception>
#include <set>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! The hidden integer that a companion changes to wake an effect. */
class Channel::Wake final : public Component {
public:
	explicit Wake(const Channel& channel) : channel_(channel) {}
	int priority() const noexcept override { return kPriorityLast; }
	void describe(ContextDescriptor& context) override
	{
		ofxgrip::ParamSetDescriptor& params = context.params();
		ofxgrip::NumericBuilder<int>(params, ofxgrip::FrameworkParams::declare(params, ofxgrip::kChannelNudgeParameterKey, ofxgrip::ParamType::Integer))
			.label("OfxGrip Channel")
			.range(0, ofxgrip::kChannelNudgeModulus - 1)
			.secret()
			.animates(false)
			.evaluateOnChange(false)
			.canUndo(false)
			.persistent(false);
	}
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override
	{
		if (!change.isClip && change.name == ofxgrip::kChannelNudgeParameterKey) {
			static_cast<EffectAdapter&>(effect).edit(kParameterIdNone, change.time, [this](ParamChange& edit) { channel_.receive(edit, channel_.receive_); });
		}
		return Error::none();
	}

private:
	const Channel& channel_;
};

/*! The link of one applied effect. */
struct Channel::Link {
	mutable std::mutex mutex;
	ChannelInstanceRecord record;
	/*! The identifier a companion knew the effect by before its first change. */
	std::string former;
	/*! The messages for every effect that this one took or leaves alone. */
	std::set<std::string> handled;
	bool written{false};
	bool ended{false};
	std::atomic<std::size_t> pending{0};
	/*! One thread at a time takes messages. */
	std::atomic<bool> receiving{false};
};

Channel::Channel(ChannelIdentity identity, std::shared_ptr<const ChannelMailbox> mailbox, ChannelSettings settings, Receive receive)
: identity_(std::move(identity)), mailbox_(std::move(mailbox)), settings_(settings), receive_(std::move(receive))
{
	if (identity_.uuid.empty()) {
		identity_.uuid = identity_.id;
	}
}

void Channel::setup(EffectDescriptor& descriptor)
{
	descriptor.updatesParameterUI = true;
	descriptor.components.push_back([this](ContextDescriptor& context) { static_cast<void>(context.add<Wake>(*this)); });
}

Channel::~Channel()
{
	stopThread();
}

// ---- the life of a link --------------------------------------------------------------------------------

std::shared_ptr<Channel::Link> Channel::linkOf(const std::string& instanceId) const
{
	return links_.of(instanceId, [&] {
		auto link = std::make_shared<Link>();
		ChannelInstanceRecord& record = link->record;
		record.pluginUuid = identity_.uuid;
		record.pluginId = identity_.id;
		record.pluginName = identity_.name;
		record.pluginVersion = identity_.version;
		record.instanceId = instanceId;
		record.processId = ofxgrip::currentProcessId();
		// A message for every effect that waits now is for the effects before this one. It would overwrite
		// the values of a new or reopened one.
		if (mailbox_ != nullptr) {
			for (const ChannelMessage& message : mailbox_->inbox(identity_.uuid)) {
				if (!message.addressed()) {
					link->handled.insert(message.id);
				}
			}
		}
		return link;
	});
}

Error Channel::start(const Instance& instance) const
{
	links_.started(instance.id());
	const std::shared_ptr<Link> link = linkOf(instance.id());
	write(*link);
	startThread();
	return Error::none();
}

void Channel::write(Link& link) const
{
	if (mailbox_ == nullptr) {
		return;
	}
	const std::lock_guard lock(link.mutex);
	if (link.ended) {
		return;
	}
	link.written = mailbox_->writeInstanceRecord(link.record).ok();
	const bool wasUnwritable = unwritable_.exchange(!link.written);
	if (!link.written && !wasUnwritable) {
		systemLog().warning("The channel's folder cannot be written: " + ofxgrip::pathText(mailbox_->root()));
	}
}

void Channel::sequenceDestroyed(const Instance& instance) const
{
	if (const std::shared_ptr<Link> link = links_.ended(instance.id())) {
		const std::lock_guard lock(link->mutex);
		link->ended = true;
		if (link->written) {
			mailbox_->removeInstanceRecord(link->record);
		}
	}
	stopThread(true);
}

void Channel::sequenceRenamed(const std::string& from, const Instance& instance) const
{
	const std::shared_ptr<Link> source = links_.find(from);
	const bool moved = links_.renamed(from, instance.id());
	const std::shared_ptr<Link> link = linkOf(instance.id());
	if (moved) {
		const std::lock_guard lock(link->mutex);
		if (link->written) {
			mailbox_->removeInstanceRecord(link->record);
		}
		link->record.instanceId = instance.id();
		link->former = from;
	} else if (source != nullptr && source != link) {
		// The duplicate took what its source took.
		std::scoped_lock lock(link->mutex, source->mutex);
		link->handled = source->handled;
		link->record.hostName = source->record.hostName;
		link->record.hostVersion = source->record.hostVersion;
	}
	write(*link);
}

void Channel::teardown()
{
	stopThread();
	for (const std::shared_ptr<Link>& link : links_.all()) {
		const std::lock_guard lock(link->mutex);
		link->ended = true;
		if (link->written) {
			mailbox_->removeInstanceRecord(link->record);
		}
	}
	links_.clear();
}

// ---- the messages -----------------------------------------------------------------------------------------

std::vector<ChannelMessage> Channel::waiting(const Link& link) const
{
	std::vector<ChannelMessage> out;
	if (mailbox_ == nullptr) {
		return out;
	}
	const std::lock_guard lock(link.mutex);
	const ChannelInstanceRecord& self = link.record;
	out = mailbox_->inbox(self.pluginUuid, self.instanceId, self.processId);
	if (!link.former.empty()) {
		for (ChannelMessage& message : mailbox_->inbox(self.pluginUuid, link.former, self.processId)) {
			if (message.addressed()) {
				out.push_back(std::move(message));
			}
		}
		std::stable_sort(out.begin(), out.end(), [](const ChannelMessage& a, const ChannelMessage& b) { return a.date < b.date; });
	}
	std::erase_if(out, [&](const ChannelMessage& message) { return !message.addressed() && link.handled.count(message.id) != 0; });
	return out;
}

std::size_t Channel::receive(ParamChange& change, const Receive& receive) const
{
	if (mailbox_ == nullptr || !receive) {
		return 0;
	}
	const std::shared_ptr<Link> link = linkOf(change.instance().id());
	// A receiver's write can bring the host back here.
	if (link->receiving.exchange(true)) {
		return 0;
	}
	struct Turn {
		std::atomic<bool>& taken;
		~Turn() { taken.store(false); }
	} const turn{link->receiving};
	std::size_t count = 0;
	for (const ChannelMessage& message : waiting(*link)) {
		if (filter && !filter(message)) {
			continue;
		}
		Error error;
		try {
			error = receive(message, change);
		} catch (const std::exception& failure) {
			// A message that stays would fail every later change of the user.
			error = Error::make(ErrorCode::Failed, "The receiver failed", failure.what());
		} catch (...) {
			error = Error::make(ErrorCode::Failed, "The receiver failed");
		}
		if (error) {
			systemLog().warning("The channel's message " + message.id + " was not taken: " + error.describe());
		} else {
			++count;
		}
		if (message.addressed()) {
			mailbox_->remove(message);
		} else {
			const std::lock_guard lock(link->mutex);
			link->handled.insert(message.id);
		}
	}
	link->pending.store(waiting(*link).size());
	return count;
}

Error Channel::publish(const std::string& instanceId, const PlistValue& payload, std::string_view name, ChannelMessage* out) const
{
	if (mailbox_ == nullptr) {
		return Error::make(ErrorCode::Unsupported, "The effect has no channel to a companion");
	}
	return mailbox_->publish(payload, identity_.uuid, instanceId, name, out);
}

Error Channel::paramChanged(ParamChange& change) const
{
	note(change, change.instance().id());
	if (settings_.receivesOnChange) {
		receive(change, receive_);
	}
	return Error::none();
}

Error Channel::updateParamsUI(ParamAppearance& params, const Instance& instance) const
{
	note(params, instance.id());
	return Error::none();
}

void Channel::note(const ParamReader& reader, const std::string& instanceId) const
{
	const std::shared_ptr<Link> link = linkOf(instanceId);
	const ofxgrip::HostProfile& profile = reader.profile().native();
	const Rational rate = reader.frameRate();
	std::pair<Time, Time> range{0, std::max<Time>(0, reader.duration().frames(rate) - 1)};
	if (ImageEffect* native = reader.native()) {
		range = native->host().time().timeBounds();
	}
	{
		const std::lock_guard lock(link->mutex);
		ChannelInstanceRecord known = link->record;
		known.hostName = profile.hostName;
		known.hostVersion = profile.hostVersion.toString();
		known.timelineIn = range.first;
		known.timelineOut = range.second;
		known.frameRate = rate.value();
		if (known == link->record) {
			return;
		}
		link->record = std::move(known);
	}
	write(*link);
}

// ---- the status ----------------------------------------------------------------------------------------------

ChannelLinkStatus Channel::status() const
{
	if (mailbox_ == nullptr || unwritable_.load()) {
		return ChannelLinkStatus::Unavailable;
	}
	return mailbox_->isCompanionPresent(settings_.presenceWindow) ? ChannelLinkStatus::Connected : ChannelLinkStatus::Idle;
}

std::string Channel::statusText() const
{
	switch (status()) {
	case ChannelLinkStatus::Connected:
		return "Companion link: connected";
	case ChannelLinkStatus::Idle:
		return "Companion link: ready; no companion present";
	default:
		return "Companion link: unavailable (the channel folder cannot be written)";
	}
}

std::size_t Channel::pendingCount(const std::string& instanceId) const
{
	const std::shared_ptr<Link> link = links_.find(instanceId);
	return link == nullptr ? 0 : link->pending.load();
}

ChannelInstanceRecord Channel::record(const std::string& instanceId) const
{
	const std::shared_ptr<Link> link = links_.find(instanceId);
	if (link == nullptr) {
		return {};
	}
	const std::lock_guard lock(link->mutex);
	return link->record;
}

// ---- the thread ---------------------------------------------------------------------------------------------

void Channel::heartbeat() const
{
	if (mailbox_ == nullptr) {
		return;
	}
	for (const std::shared_ptr<Link>& link : links_.all()) {
		write(*link);
		link->pending.store(waiting(*link).size());
	}
	mailbox_->removeStaleInstanceRecords(settings_.presenceWindow * 4);
	mailbox_->removeStaleBroadcasts(identity_.uuid, settings_.broadcastLifetime);
}

void Channel::startThread() const
{
	const std::lock_guard lock(threadMutex_);
	if (thread_.joinable() || mailbox_ == nullptr || settings_.heartbeatInterval <= 0) {
		return;
	}
	stopping_ = std::make_shared<bool>(false);
	thread_ = std::thread([this, stopping = stopping_] { run(*stopping); });
}

void Channel::stopThread(bool ifIdle) const
{
	std::thread ending;
	{
		const std::lock_guard lock(threadMutex_);
		// A new effect has its link before it asks for the thread.
		if (ifIdle && !links_.ids().empty()) {
			return;
		}
		if (stopping_ != nullptr) {
			*stopping_ = true;
		}
		ending.swap(thread_);
	}
	wake_.notify_all();
	if (ending.joinable()) {
		ending.join();
	}
}

bool Channel::heartbeatRunning() const
{
	const std::lock_guard lock(threadMutex_);
	return thread_.joinable();
}

void Channel::run(const bool& stopping) const
{
	const std::chrono::duration<double> beat(settings_.heartbeatInterval);
	std::unique_lock lock(threadMutex_);
	while (!wake_.wait_for(lock, beat, [&stopping] { return stopping; })) {
		lock.unlock();
		heartbeat();
		lock.lock();
	}
}

OFXGRIP_AEGRIP_NAMESPACE_END
