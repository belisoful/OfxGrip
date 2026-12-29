// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/features/Channel.hpp>

#include <ofxgrip/core/NativeWindow.hpp>
#include <ofxgrip/core/PathText.hpp>
#include <ofxgrip/core/Uuid.hpp>
#include <ofxgrip/ofx/components/Priority.hpp>
#include <ofxgrip/ofx/effect/FrameworkParams.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <algorithm>
#include <chrono>
#include <exception>
#include <tuple>

OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! A timeline size another process stated longer ago is left over from an earlier host session. */
constexpr double kStaleTimelineSizeSeconds = 24 * 3600.0;

/*! Holds a flag that one caller at a time can have. */
class Turn {
public:
	explicit Turn(std::atomic<bool>& taken) : taken_(taken), mine_(!taken.exchange(true)) {}
	~Turn()
	{
		if (mine_) {
			taken_.store(false);
		}
	}
	Turn(const Turn&) = delete;
	Turn& operator=(const Turn&) = delete;
	bool mine() const noexcept { return mine_; }

private:
	std::atomic<bool>& taken_;
	bool mine_;
};

}  // namespace

Channel::Channel(Receive receive, ChannelOptions options) : receive_(std::move(receive)), options_(std::move(options)), mailbox_(options_.mailbox) {}

Channel::~Channel()
{
	stop();
}

int Channel::priority() const noexcept
{
	return kPriorityLast;
}

void Channel::describe(ContextDescriptor& context)
{
	NumericBuilder<int>(context.params(), FrameworkParams::declare(context.params(), kChannelNudgeParameterKey, ParamType::Integer))
		.label("OfxGrip Channel")
		.range(0, kChannelNudgeModulus - 1)
		.secret()
		.animates(false)
		.evaluateOnChange(false)
		.canUndo(false)
		.persistent(false);
}

// ---- the life of the link --------------------------------------------------------------------------------

Error Channel::created(ImageEffect& effect)
{
	HostInstance& host = effect.host();
	effect_ = &effect;
	if (mailbox_ == nullptr) {
		mailbox_ = std::make_shared<const ChannelMailbox>(host.paths().channelDirectory());
	}
	{
		const std::lock_guard lock(recordMutex_);
		record_.pluginUuid = options_.uuid.empty() ? host.pluginId() : options_.uuid;
		record_.pluginId = host.pluginId();
		record_.pluginName = host.effectLabel();
		record_.pluginVersion = options_.version;
		record_.instanceId = makeUuid();
		record_.processId = currentProcessId();
		record_.hostName = host.profile().hostName;
		record_.hostVersion = host.profile().hostVersion.toString();
		std::tie(record_.timelineIn, record_.timelineOut) = host.time().timeBounds();
		record_.frameRate = host.time().frameRate();
		// A message for every instance that waits now is for the instances before this one. It would overwrite
		// the values of a new or reopened one.
		for (const ChannelMessage& message : mailbox_->inbox(record_.pluginUuid)) {
			if (!message.addressed()) {
				handled_.insert(message.id);
			}
		}
		ended_ = false;
	}
	if (write()) {
		// Resolve's script states the timeline's size here and creates no folder.
		std::error_code ec;
		std::filesystem::create_directories(mailbox_->timelineDirectory(), ec);
	} else {
		host.log().warning("The channel's folder cannot be written: " + pathText(mailbox_->root()));
	}
	if (options_.pickupInterval > 0) {
		pickup_ = std::make_shared<Pickup>();
		pickup_->channel = this;
	}
	if (options_.heartbeatInterval > 0 || pickup_ != nullptr) {
		stopping_ = false;
		thread_ = std::thread([this] { run(); });
	}
	return Error::none();
}

void Channel::destroyed(ImageEffect&) noexcept
{
	stop();
	effect_ = nullptr;
}

void Channel::stop() noexcept
{
	if (pickup_ != nullptr) {
		const std::lock_guard lock(pickup_->mutex);
		pickup_->channel = nullptr;
	}
	{
		const std::lock_guard lock(threadMutex_);
		stopping_ = true;
	}
	wake_.notify_all();
	if (thread_.joinable()) {
		thread_.join();
	}
	const std::lock_guard lock(recordMutex_);
	if (!ended_ && written_) {
		mailbox_->removeInstanceRecord(record_);
	}
	ended_ = true;
	written_ = false;
	record_ = {};
}

bool Channel::write()
{
	const std::lock_guard lock(recordMutex_);
	written_ = !ended_ && mailbox_->writeInstanceRecord(record_).ok();
	return written_;
}

void Channel::refreshTimeline(ImageEffect& effect)
{
	const std::pair<Time, Time> bounds = effect.host().time().timeBounds();
	const double rate = effect.host().time().frameRate();
	{
		const std::lock_guard lock(recordMutex_);
		if (record_.timelineIn == bounds.first && record_.timelineOut == bounds.second && record_.frameRate == rate) {
			return;
		}
		record_.timelineIn = bounds.first;
		record_.timelineOut = bounds.second;
		record_.frameRate = rate;
	}
	write();
}

ChannelInstanceRecord Channel::record() const
{
	const std::lock_guard lock(recordMutex_);
	return record_;
}

// ---- the messages -----------------------------------------------------------------------------------------

Error Channel::changed(ImageEffect& effect, const InstanceChangedArgs&)
{
	refreshTimeline(effect);
	receive();
	return Error::none();
}

Error Channel::syncPrivateData(ImageEffect& effect)
{
	refreshTimeline(effect);
	receive();
	return Error::none();
}

std::vector<ChannelMessage> Channel::waiting() const
{
	const ChannelInstanceRecord self = record();
	if (self.instanceId.empty()) {
		return {};
	}
	std::vector<ChannelMessage> messages = mailbox_->inbox(self.pluginUuid, self.instanceId, self.processId);
	const std::lock_guard lock(recordMutex_);
	std::erase_if(messages, [this](const ChannelMessage& message) { return !message.addressed() && handled_.count(message.id) != 0; });
	return messages;
}

std::size_t Channel::receive()
{
	if (effect_ == nullptr || !receive_) {
		return 0;
	}
	// A receiver's write can bring the host back here, and a save can call on another thread during a pickup.
	const Turn turn(receiving_);
	if (!turn.mine()) {
		retryPickup_.store(true);
		return 0;
	}
	HostInstance& host = effect_->host();
	std::size_t count = 0;
	for (const ChannelMessage& message : waiting()) {
		if (filter && !filter(message)) {
			continue;
		}
		Error error;
		{
			const ParamSet::Edit undo(effect_->params(), message.name.empty() ? host.effectLabel() : message.name);
			if (!host.canWrite()) {
				retryPickup_.store(true);
				break;
			}
			try {
				error = receive_(*effect_, message);
			} catch (const std::exception& failure) {
				// A message that stays would fail at every later action.
				error = Error::make(ErrorCode::Failed, "The receiver failed", failure.what());
			} catch (...) {
				error = Error::make(ErrorCode::Failed, "The receiver failed");
			}
		}
		if (error) {
			host.log().warning("The channel's message " + message.id + " was not taken: " + error.describe());
		} else {
			++count;
		}
		if (message.addressed()) {
			mailbox_->remove(message);
		} else {
			const std::lock_guard lock(recordMutex_);
			handled_.insert(message.id);
		}
	}
	pending_.store(waiting().size());
	return count;
}

Error Channel::publish(const PlistValue& payload, std::string_view name, ChannelMessage* out) const
{
	const ChannelInstanceRecord self = record();
	if (self.instanceId.empty()) {
		return Error::make(ErrorCode::WrongPhase, "The channel has no instance");
	}
	return mailbox_->publish(payload, self.pluginUuid, self.instanceId, name, out);
}

ChannelLinkStatus Channel::status() const
{
	{
		const std::lock_guard lock(recordMutex_);
		if (!written_) {
			return ChannelLinkStatus::Unavailable;
		}
	}
	return mailbox_->isCompanionPresent(options_.presenceWindow) ? ChannelLinkStatus::Connected : ChannelLinkStatus::Idle;
}

std::string Channel::statusText() const
{
	return std::string(channelStatusText(status()));
}

// ---- the thread -------------------------------------------------------------------------------------------

void Channel::heartbeat()
{
	const std::string uuid = record().pluginUuid;
	if (uuid.empty()) {
		return;
	}
	write();
	mailbox_->removeStaleInstanceRecords(options_.presenceWindow * 4);
	mailbox_->removeStaleTimelineSizes(kStaleTimelineSizeSeconds);
	mailbox_->removeStaleBroadcasts(uuid, options_.broadcastLifetime);
	pending_.store(waiting().size());
}

void Channel::run()
{
	using Clock = std::chrono::steady_clock;
	const auto seconds = [](double value) { return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(value)); };
	const bool beats = options_.heartbeatInterval > 0;
	const Clock::duration beat = seconds(options_.heartbeatInterval);
	Clock::time_point nextBeat = Clock::now() + beat;
	std::unique_lock lock(threadMutex_);
	while (!stopping_) {
		Clock::time_point next = pickup_ != nullptr ? Clock::now() + seconds(options_.pickupInterval) : nextBeat;
		if (beats) {
			next = std::min(next, nextBeat);
		}
		if (wake_.wait_until(lock, next, [this] { return stopping_; })) {
			break;
		}
		lock.unlock();
		if (beats && Clock::now() >= nextBeat) {
			heartbeat();
			nextBeat = Clock::now() + beat;
			retryPickup_.store(true);
		}
		if (pickup_ != nullptr) {
			checkInbox();
		}
		lock.lock();
	}
}

void Channel::checkInbox()
{
	std::error_code ec;
	// Read before the messages, so a message that arrives in between is seen at the next look.
	const std::filesystem::file_time_type seen = std::filesystem::last_write_time(mailbox_->inboxDirectory(record().pluginUuid), ec);
	const bool retry = retryPickup_.exchange(false);
	if (ec || (seen == inboxSeen_ && !retry)) {
		return;
	}
	inboxSeen_ = seen;
	pending_.store(waiting().size());
	if (pendingCount() == 0 || pickup_->posted.exchange(true)) {
		return;
	}
	const bool posted = postToWindowThread([pickup = pickup_] {
		pickup->posted.store(false);
		const std::lock_guard lock(pickup->mutex);
		if (pickup->channel != nullptr) {
			pickup->channel->pickUp();
		}
	});
	if (!posted) {
		pickup_->posted.store(false);
	}
}

void Channel::pickUp()
{
	// The host can run its event loop inside an action.
	if (HostInstance::threadPhase() != Phase::None) {
		retryPickup_.store(true);
		return;
	}
	try {
		receive();
	} catch (const std::exception& failure) {
		effect_->host().log().warning(std::string("The waiting messages were not taken: ") + failure.what());
	}
}

OFXGRIP_NAMESPACE_END
