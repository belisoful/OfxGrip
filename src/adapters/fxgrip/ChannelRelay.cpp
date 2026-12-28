// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/ChannelRelay.hpp>

#include <ofxgrip/core/PathText.hpp>
#include <ofxgrip/core/NativeWindow.hpp>

#include <algorithm>
#include <chrono>
#include <exception>
#include <optional>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

ChannelSettings ChannelSettings::fromManifest(const EffectManifest& manifest)
{
	ChannelSettings s;
	s.applyOnReceive = manifest.property("channelApplyOnReceive", true);
	s.keyframes = manifest.property("channelKeyframes", true);
	s.undo = manifest.property("channelUndo", true);
	s.pickup = manifest.property("channelPickup", false);
	if (auto it = manifest.properties.find("channelBroadcastLifetime"); it != manifest.properties.end()) {
		s.broadcastLifetime = std::max(0.0, it->second.toDouble(s.broadcastLifetime));
	}
	if (auto it = manifest.properties.find("channelHeartbeat"); it != manifest.properties.end()) {
		const double seconds = it->second.toDouble(s.heartbeatInterval);
		s.heartbeatInterval = seconds > 0 ? seconds : 0;
	}
	s.presenceWindow = s.heartbeatInterval > 0 ? s.heartbeatInterval * 3 : 45.0;
	if (auto it = manifest.properties.find("channelStatus"); it != manifest.properties.end() && it->second.is<std::string>()) {
		s.statusKey = it->second.as<std::string>();
	}
	return s;
}

namespace {

/*! A timeline-size statement of another process older than a day is a leftover of an earlier
    host session. */
constexpr double kStaleTimelineSizeSeconds = 24 * 3600.0;

/*! Holds a flag for a scope. */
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

Error channelPreset(const ChannelMessage& message, Preset& out)
{
	Preset preset;
	if (Error e = Preset::fromPlist(message.payload, preset)) {
		return e;
	}
	out = std::move(preset);
	return Error::none();
}

ChannelRelayExtension::ChannelRelayExtension(std::shared_ptr<ChannelMailbox> mailbox, ChannelSettings settings, MetaManager* meta)
: mailbox_(std::move(mailbox)), settings_(std::move(settings)), meta_(meta)
{
}

ChannelRelayExtension::~ChannelRelayExtension()
{
	stop();
}

std::vector<EventId> ChannelRelayExtension::interests() const
{
	std::vector<EventId> events{EventId::InstanceChanged, EventId::SyncPrivateData, EventId::DestroyInstance};
	if (picksUp()) {
		events.push_back(EventId::AddedToDocument);
	}
	return events;
}

int ChannelRelayExtension::priority(EventId id) const
{
	return id == EventId::InstanceChanged ? kPriorityLast : Extension::priority(id);
}

bool ChannelRelayExtension::load(EffectHost& host, int index)
{
	if (!Extension::load(host, index)) {
		return false;
	}
	presets_ = std::make_unique<PresetManager>(host, meta_);
	HostServices& services = host.services();
	if (!settings_.statusKey.empty()) {
		const ParameterId id = services.parameters().idForKey(settings_.statusKey);
		const ParameterSpec* spec = services.parameters().spec(id);
		if (spec != nullptr && (spec->type == ParameterType::Status || spec->type == ParameterType::String)) {
			statusId_ = id;
		}
	}
	{
		std::lock_guard<std::mutex> lock(recordMutex_);
		const EffectManifest& manifest = host.manifest();
		const Identity& identity = services.identity();
		record_.pluginUuid = manifest.identity.uuid.empty() ? identity.pluginId : manifest.identity.uuid;
		record_.pluginId = identity.pluginId;
		record_.pluginName = manifest.identity.name;
		record_.pluginVersion = manifest.version.toString();
		record_.instanceId = identity.instanceId;
		record_.processId = currentProcessId();
		record_.hostName = services.profile().hostName;
		record_.hostVersion = services.profile().hostVersion.toString();
	}
	refreshTimeline();
	if (mailbox_ != nullptr) {
		leaveEarlierBroadcasts();
		ChannelInstanceRecord copy = record();
		if (mailbox_->writeInstanceRecord(copy).ok()) {
			std::lock_guard<std::mutex> lock(recordMutex_);
			record_.lastSeen = copy.lastSeen;
			registered_ = true;
			// A Resolve script's EDL export states the timeline size here and creates no folder.
			std::error_code ec;
			std::filesystem::create_directories(mailbox_->timelineDirectory(), ec);
		} else {
			services.log().warning("The instance channel folder cannot be written: " + pathText(mailbox_->root()));
		}
	}
	refreshStatus();
	writeStatusParameter();
	if (picksUp() && mailbox_ != nullptr) {
		pickup_ = std::make_shared<Pickup>();
		pickup_->relay = this;
		prepareWindowThread();
	}
	startHeartbeat();
	return true;
}

ChannelInstanceRecord ChannelRelayExtension::record() const
{
	std::lock_guard<std::mutex> lock(recordMutex_);
	return record_;
}

std::string ChannelRelayExtension::statusText() const
{
	switch (status()) {
	case ChannelLinkStatus::Unavailable:
		return "Companion link: unavailable (the channel folder cannot be written)";
	case ChannelLinkStatus::Idle:
		return "Companion link: ready; no companion present";
	case ChannelLinkStatus::Connected:
		return "Companion link: connected";
	}
	return "Companion link: unknown";
}

void ChannelRelayExtension::refreshTimeline()
{
	if (host() == nullptr) {
		return;
	}
	TimeService& time = host()->services().time();
	const std::pair<Time, Time> bounds = time.timeBounds();
	const double rate = time.frameRate();
	bool changed = false;
	{
		std::lock_guard<std::mutex> lock(recordMutex_);
		changed = registered_ && (record_.timelineIn != bounds.first || record_.timelineOut != bounds.second || record_.frameRate != rate);
		record_.timelineIn = bounds.first;
		record_.timelineOut = bounds.second;
		record_.frameRate = rate;
	}
	if (changed) {
		heartbeat();
	}
}

ChannelLinkStatus ChannelRelayExtension::refreshStatus()
{
	ChannelLinkStatus status = ChannelLinkStatus::Unavailable;
	bool registered = false;
	{
		std::lock_guard<std::mutex> lock(recordMutex_);
		registered = registered_;
	}
	if (mailbox_ != nullptr && registered) {
		status = mailbox_->isCompanionPresent(settings_.presenceWindow) ? ChannelLinkStatus::Connected : ChannelLinkStatus::Idle;
	}
	status_.store(status);
	return status;
}

bool ChannelRelayExtension::alreadyHandled(const ChannelMessage& message) const
{
	return !message.addressed() && handledBroadcasts_.count(message.id) != 0;
}

std::vector<ChannelRelayExtension::WaitingPreset> ChannelRelayExtension::waitingPresets(const ChannelInstanceRecord& self) const
{
	std::vector<WaitingPreset> out;
	for (ChannelMessage& message : mailbox_->inbox(self.pluginUuid, self.instanceId, self.processId)) {
		Preset preset;
		if (channelPreset(message, preset).ok()) {
			out.push_back({std::move(message), std::move(preset)});
		}
	}
	return out;
}

std::size_t ChannelRelayExtension::countPending(const std::vector<WaitingPreset>& waiting) const
{
	std::lock_guard<std::mutex> lock(recordMutex_);
	std::size_t count = 0;
	for (const WaitingPreset& each : waiting) {
		if (!alreadyHandled(each.message)) {
			++count;
		}
	}
	return count;
}

void ChannelRelayExtension::leaveEarlierBroadcasts()
{
	std::lock_guard<std::mutex> lock(recordMutex_);
	for (const ChannelMessage& message : mailbox_->inbox(record_.pluginUuid)) {
		if (!message.addressed()) {
			handledBroadcasts_.insert(message.id);
		}
	}
}

void ChannelRelayExtension::heartbeat()
{
	if (mailbox_ == nullptr) {
		return;
	}
	ChannelInstanceRecord copy;
	{
		std::lock_guard<std::mutex> lock(recordMutex_);
		if (!registered_) {
			return;
		}
		copy = record_;
	}
	if (mailbox_->writeInstanceRecord(copy).ok()) {
		std::lock_guard<std::mutex> lock(recordMutex_);
		record_.lastSeen = copy.lastSeen;
	}
	mailbox_->removeStaleInstanceRecords(settings_.presenceWindow * 4);
	mailbox_->removeStaleTimelineSizes(kStaleTimelineSizeSeconds);
	mailbox_->removeStaleBroadcasts(copy.pluginUuid, settings_.broadcastLifetime);
	refreshStatus();
	pending_.store(countPending(waitingPresets(copy)));
}

std::size_t ChannelRelayExtension::processInbox()
{
	if (mailbox_ == nullptr || presets_ == nullptr) {
		return 0;
	}
	// A save can call on another thread while a pickup runs.
	const Turn turn(processing_);
	if (!turn.mine()) {
		retryPickup_.store(true);
		return 0;
	}
	const ChannelInstanceRecord self = record();
	std::size_t applied = 0;
	PresetApplyOptions options;
	options.ignoreKeyframes = !settings_.keyframes;
	HostServices& services = host()->services();
	const bool outside = services.phase() == Phase::None;
	for (const auto& [message, preset] : waitingPresets(self)) {
		{
			std::lock_guard<std::mutex> lock(recordMutex_);
			if (alreadyHandled(message)) {
				continue;
			}
		}
		if (filter && !filter(message)) {
			continue;
		}
		Error error;
		{
			std::optional<EditScope> scope;
			if (settings_.undo || outside) {
				scope.emplace(services, "Apply " + (message.name.empty() ? preset.name : message.name), false);
				if (outside && !scope->open()) {
					retryPickup_.store(true);
					break;
				}
			}
			error = presets_->apply(preset, options);
		}
		if (error) {
			services.log().warning("The channel preset " + message.id + " did not apply cleanly: " + error.describe());
		} else {
			++applied;
		}
		if (message.addressed()) {
			mailbox_->remove(message);
		} else {
			std::lock_guard<std::mutex> lock(recordMutex_);
			handledBroadcasts_.insert(message.id);
		}
	}
	pending_.store(countPending(waitingPresets(self)));
	return applied;
}

Error ChannelRelayExtension::publishCapture(std::string_view name, bool keyframes, ChannelMessage* out)
{
	if (mailbox_ == nullptr || presets_ == nullptr) {
		return Error::make(ErrorCode::Unsupported, "The instance channel is unavailable");
	}
	PresetCaptureOptions options;
	options.keyframes = keyframes;
	const ChannelInstanceRecord self = record();
	const Preset preset = presets_->capture(name, "", options);
	return mailbox_->publish(preset.toPlist(), self.pluginUuid, self.instanceId, name, out);
}

void ChannelRelayExtension::writeStatusParameter()
{
	if (statusId_ == kParameterIdNone || host() == nullptr || !phaseAllowsParameterWrites(host()->services().phase())) {
		return;
	}
	const std::string text = statusText();
	if (text == writtenStatus_) {
		return;
	}
	if (host()->services().parameters().setCurrent(statusId_, Value(text)).ok()) {
		writtenStatus_ = text;
	}
}

void ChannelRelayExtension::handle(Event& event)
{
	if (event.id == EventId::DestroyInstance) {
		stop();
		return;
	}
	prepareWindowThread();
	if (event.id == EventId::AddedToDocument) {
		added_.store(true);
		return;
	}
	if (event.id == EventId::InstanceChanged) {
		const auto* change = dynamic_cast<const ChangeEvent*>(&event);
		if (change != nullptr && change->parameter == statusId_ && statusId_ != kParameterIdNone) {
			return;
		}
	}
	refreshTimeline();
	refreshStatus();
	if (settings_.applyOnReceive) {
		processInbox();
	}
	writeStatusParameter();
}

void ChannelRelayExtension::startHeartbeat()
{
	if ((settings_.heartbeatInterval <= 0 && pickup_ == nullptr) || mailbox_ == nullptr || thread_.joinable()) {
		return;
	}
	{
		std::lock_guard<std::mutex> lock(threadMutex_);
		stopping_ = false;
	}
	thread_ = std::thread([this] { run(); });
}

void ChannelRelayExtension::run()
{
	using Clock = std::chrono::steady_clock;
	const auto seconds = [](double value) { return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(value)); };
	const bool beats = settings_.heartbeatInterval > 0;
	const Clock::duration beat = seconds(settings_.heartbeatInterval);
	const Clock::duration look = seconds(settings_.pickupInterval);
	Clock::time_point nextBeat = Clock::now() + beat;
	std::unique_lock<std::mutex> lock(threadMutex_);
	while (!stopping_) {
		Clock::time_point next = pickup_ != nullptr ? Clock::now() + look : nextBeat;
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
			if (pendingCount() > 0) {
				retryPickup_.store(true);
				// Windows can lose a post when the thread that asked for its window ends.
				if (pickup_ != nullptr) {
					pickup_->posted.store(false);
				}
			}
		}
		if (pickup_ != nullptr) {
			checkInbox();
		}
		lock.lock();
	}
}

void ChannelRelayExtension::checkInbox()
{
	if (!added_.load()) {
		return;
	}
	const ChannelInstanceRecord self = record();
	std::error_code ec;
	// Read before the messages, so a message that arrives in between is seen at the next look.
	const std::filesystem::file_time_type changed = std::filesystem::last_write_time(mailbox_->inboxDirectory(self.pluginUuid), ec);
	const bool retry = retryPickup_.exchange(false);
	if (ec || (changed == inboxSeen_ && !retry)) {
		return;
	}
	inboxSeen_ = changed;
	pending_.store(countPending(waitingPresets(self)));
	if (pendingCount() > 0) {
		postPickup();
	}
}

void ChannelRelayExtension::postPickup()
{
	if (pickup_->posted.exchange(true)) {
		return;
	}
	const bool posted = postToWindowThread([pickup = pickup_] {
		pickup->posted.store(false);
		const std::lock_guard<std::recursive_mutex> lock(pickup->mutex);
		if (pickup->relay != nullptr) {
			pickup->relay->pickUp();
		}
	});
	if (posted) {
		refusalLogged_ = false;
		return;
	}
	pickup_->posted.store(false);
	if (!refusalLogged_) {
		refusalLogged_ = true;
		host()->services().log().info(std::to_string(pendingCount()) + " channel preset(s) wait for the next callback: the window thread takes no work");
	}
}

void ChannelRelayExtension::pickUp()
{
	HostServices& services = host()->services();
	// The host can run its event loop inside an action.
	if (services.phase() != Phase::None) {
		retryPickup_.store(true);
		return;
	}
	try {
		if (const std::size_t count = processInbox(); count > 0) {
			services.log().info("Applied " + std::to_string(count) + " waiting channel preset(s) outside an action");
		}
	} catch (const std::exception& e) {
		services.log().warning(std::string("The waiting channel presets did not apply: ") + e.what());
	}
}

/*! Makes the window Windows needs for posted work, so the pickup need not ask the host's thread for it. */
void ChannelRelayExtension::prepareWindowThread()
{
	if (pickup_ == nullptr || windowThreadReady_.load() || !isWindowThread()) {
		return;
	}
	if (postToWindowThread([] {})) {
		windowThreadReady_.store(true);
		retryPickup_.store(true);
	}
}

void ChannelRelayExtension::stop()
{
	if (pickup_ != nullptr) {
		const std::lock_guard<std::recursive_mutex> lock(pickup_->mutex);
		pickup_->relay = nullptr;
	}
	{
		std::lock_guard<std::mutex> lock(threadMutex_);
		stopping_ = true;
	}
	wake_.notify_all();
	if (thread_.joinable()) {
		thread_.join();
	}
	ChannelInstanceRecord copy;
	{
		std::lock_guard<std::mutex> lock(recordMutex_);
		if (!registered_) {
			return;
		}
		registered_ = false;
		copy = record_;
	}
	if (mailbox_ != nullptr) {
		mailbox_->removeInstanceRecord(copy);
	}
	status_.store(ChannelLinkStatus::Unavailable);
}

OFXGRIP_FXGRIP_NAMESPACE_END
