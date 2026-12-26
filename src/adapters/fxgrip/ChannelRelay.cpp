// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/ChannelRelay.hpp>

#include <chrono>
#include <optional>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

ChannelSettings ChannelSettings::fromManifest(const EffectManifest& manifest)
{
	ChannelSettings s;
	s.applyOnReceive = manifest.property("channelApplyOnReceive", true);
	s.keyframes = manifest.property("channelKeyframes", true);
	s.undo = manifest.property("channelUndo", true);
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
	return {EventId::InstanceChanged, EventId::SyncPrivateData, EventId::DestroyInstance};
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
		ChannelInstanceRecord copy = record();
		if (mailbox_->writeInstanceRecord(copy).ok()) {
			std::lock_guard<std::mutex> lock(recordMutex_);
			record_.lastSeen = copy.lastSeen;
			registered_ = true;
			// A Resolve script's EDL export states the timeline size here and creates no folder.
			std::error_code ec;
			std::filesystem::create_directories(mailbox_->timelineDirectory(), ec);
		} else {
			services.log().warning("The instance channel folder cannot be written: " + mailbox_->root().string());
		}
	}
	refreshStatus();
	writeStatusParameter();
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

bool ChannelRelayExtension::alreadyApplied(const ChannelMessage& message) const
{
	return !message.addressed() && appliedBroadcasts_.count(message.id) != 0;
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
		if (!alreadyApplied(each.message)) {
			++count;
		}
	}
	return count;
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
	refreshStatus();
	pending_.store(countPending(waitingPresets(copy)));
}

std::size_t ChannelRelayExtension::processInbox()
{
	if (mailbox_ == nullptr || presets_ == nullptr || processing_) {
		return 0;
	}
	const ChannelInstanceRecord self = record();
	processing_ = true;
	std::size_t applied = 0;
	PresetApplyOptions options;
	options.ignoreKeyframes = !settings_.keyframes;
	HostServices& services = host()->services();
	for (const auto& [message, preset] : waitingPresets(self)) {
		{
			std::lock_guard<std::mutex> lock(recordMutex_);
			if (alreadyApplied(message)) {
				continue;
			}
		}
		if (filter && !filter(message)) {
			continue;
		}
		Error error;
		{
			std::optional<EditScope> scope;
			if (settings_.undo) {
				scope.emplace(services, "Apply " + (message.name.empty() ? preset.name : message.name), false);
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
			appliedBroadcasts_.insert(message.id);
		}
	}
	pending_.store(countPending(waitingPresets(self)));
	processing_ = false;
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
	if (settings_.heartbeatInterval <= 0 || mailbox_ == nullptr || thread_.joinable()) {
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
	const auto interval = std::chrono::duration<double>(settings_.heartbeatInterval);
	std::unique_lock<std::mutex> lock(threadMutex_);
	while (!stopping_) {
		if (wake_.wait_for(lock, interval, [this] { return stopping_; })) {
			break;
		}
		lock.unlock();
		heartbeat();
		lock.lock();
	}
}

void ChannelRelayExtension::stop()
{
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
