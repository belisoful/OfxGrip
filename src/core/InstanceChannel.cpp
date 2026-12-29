// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/InstanceChannel.hpp>

#include <ofxgrip/core/PathText.hpp>
#include <ofxgrip/core/SharedFile.hpp>
#include <ofxgrip/core/Uuid.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <fstream>
#include <system_error>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr const char* kExtension = ".plist";

namespace keys {
constexpr const char* kPluginUuid = "pluginUUID";
constexpr const char* kPluginId = "pluginID";
constexpr const char* kPluginName = "pluginName";
constexpr const char* kPluginVersion = "pluginVersion";
constexpr const char* kInstanceId = "instanceID";
constexpr const char* kProcessId = "processID";
constexpr const char* kHostName = "hostName";
constexpr const char* kHostVersion = "hostVersion";
constexpr const char* kTimelineIn = "timelineIn";
constexpr const char* kTimelineOut = "timelineOut";
constexpr const char* kFrameRate = "frameRate";
constexpr const char* kLastSeen = "lastSeen";
constexpr const char* kIdentifier = "identifier";
constexpr const char* kVersion = "version";
constexpr const char* kId = "id";
constexpr const char* kKind = "kind";
constexpr const char* kSender = "sender";
constexpr const char* kName = "name";
constexpr const char* kDate = "date";
constexpr const char* kPreset = "preset";
}  // namespace keys

/*! A file-name component: characters outside letters, digits, `-`, `_`, and `.` become `_`. */
std::string safeName(std::string_view text)
{
	std::string out;
	for (char c : text) {
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
		out.push_back(ok ? c : '_');
	}
	if (out.empty() || out == "." || out == "..") {
		out = "_";
	}
	return out;
}

std::string stringAt(const PlistValue& plist, const char* key)
{
	const PlistValue* v = plist.get(key);
	return v != nullptr && v->is<std::string>() ? v->as<std::string>() : std::string();
}

std::int64_t integerAt(const PlistValue& plist, const char* key)
{
	const PlistValue* v = plist.get(key);
	return v == nullptr ? 0 : v->toInteger(0);
}

double realAt(const PlistValue& plist, const char* key)
{
	const PlistValue* v = plist.get(key);
	return v == nullptr ? 0.0 : v->toDouble(0.0);
}

/*! Whether two times in milliseconds lie more than `seconds` apart. A time that far in the future
    comes from a clock that was wrong. */
bool isApartBy(double seconds, std::int64_t now, std::int64_t then) noexcept
{
	return std::abs(static_cast<double>(now) - static_cast<double>(then)) > seconds * 1000.0;
}

std::string reasonOf(const Error& error)
{
	for (const auto& [key, value] : error.context()) {
		if (key == "reason") {
			return value;
		}
	}
	return error.describe();
}

bool readPlistFile(const std::filesystem::path& file, PlistValue& out)
{
	std::string text;
	if (!readSharedFile(file, text)) {
		return false;
	}
	return parsePlist(text, out).ok();
}

/*! The message and record files in a folder, skipping temporary files. */
std::vector<std::filesystem::path> plistFiles(const std::filesystem::path& directory)
{
	std::vector<std::filesystem::path> out;
	std::error_code ec;
	for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
		std::error_code typeError;
		if (it->is_regular_file(typeError) && it->path().extension() == kExtension) {
			out.push_back(it->path());
		}
	}
	return out;
}

void sortOldestFirst(std::vector<ChannelMessage>& messages)
{
	std::sort(messages.begin(), messages.end(), [](const ChannelMessage& a, const ChannelMessage& b) { return a.date != b.date ? a.date < b.date : a.id < b.id; });
}

}  // namespace

std::int64_t channelNow()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::int64_t currentProcessId()
{
#if defined(_WIN32)
	return static_cast<std::int64_t>(GetCurrentProcessId());
#else
	return static_cast<std::int64_t>(getpid());
#endif
}

// ---- ChannelInstanceRecord ----------------------------------------------------------------------

PlistValue ChannelInstanceRecord::toPlist() const
{
	PlistDict dict;
	dict.emplace_back(keys::kPluginUuid, PlistValue(pluginUuid));
	dict.emplace_back(keys::kPluginId, PlistValue(pluginId));
	dict.emplace_back(keys::kPluginName, PlistValue(pluginName));
	dict.emplace_back(keys::kPluginVersion, PlistValue(pluginVersion));
	dict.emplace_back(keys::kInstanceId, PlistValue(instanceId));
	dict.emplace_back(keys::kProcessId, PlistValue(processId));
	dict.emplace_back(keys::kHostName, PlistValue(hostName));
	dict.emplace_back(keys::kHostVersion, PlistValue(hostVersion));
	dict.emplace_back(keys::kTimelineIn, PlistValue(timelineIn));
	dict.emplace_back(keys::kTimelineOut, PlistValue(timelineOut));
	dict.emplace_back(keys::kFrameRate, PlistValue(frameRate));
	dict.emplace_back(keys::kLastSeen, PlistValue(lastSeen));
	return PlistValue(std::move(dict));
}

bool ChannelInstanceRecord::fromPlist(const PlistValue& plist, ChannelInstanceRecord& out)
{
	if (plist.tryAs<PlistDict>() == nullptr) {
		return false;
	}
	ChannelInstanceRecord r;
	r.pluginUuid = stringAt(plist, keys::kPluginUuid);
	r.instanceId = stringAt(plist, keys::kInstanceId);
	if (r.pluginUuid.empty() || r.instanceId.empty()) {
		return false;
	}
	r.pluginId = stringAt(plist, keys::kPluginId);
	r.pluginName = stringAt(plist, keys::kPluginName);
	r.pluginVersion = stringAt(plist, keys::kPluginVersion);
	r.processId = integerAt(plist, keys::kProcessId);
	r.hostName = stringAt(plist, keys::kHostName);
	r.hostVersion = stringAt(plist, keys::kHostVersion);
	r.timelineIn = realAt(plist, keys::kTimelineIn);
	r.timelineOut = realAt(plist, keys::kTimelineOut);
	r.frameRate = realAt(plist, keys::kFrameRate);
	r.lastSeen = integerAt(plist, keys::kLastSeen);
	out = std::move(r);
	return true;
}

std::string ChannelInstanceRecord::recordName() const
{
	return std::to_string(processId) + "-" + safeName(instanceId);
}

bool ChannelInstanceRecord::isStaleAfter(double seconds, std::int64_t now) const
{
	return isApartBy(seconds, now, lastSeen);
}

// ---- ChannelMessage -----------------------------------------------------------------------------

PlistValue ChannelMessage::toPlist() const
{
	PlistDict dict;
	dict.emplace_back(keys::kId, PlistValue(id));
	dict.emplace_back(keys::kKind, PlistValue(kind));
	dict.emplace_back(keys::kPluginUuid, PlistValue(pluginUuid));
	dict.emplace_back(keys::kInstanceId, PlistValue(instanceId));
	dict.emplace_back(keys::kProcessId, PlistValue(processId));
	dict.emplace_back(keys::kSender, PlistValue(sender));
	dict.emplace_back(keys::kName, PlistValue(name));
	dict.emplace_back(keys::kDate, PlistValue(date));
	dict.emplace_back(keys::kPreset, payload);
	return PlistValue(std::move(dict));
}

Error ChannelMessage::fromPlist(const PlistValue& plist, ChannelMessage& out)
{
	if (plist.tryAs<PlistDict>() == nullptr) {
		return Error::make(ErrorCode::Codec, "The channel message is not a dictionary");
	}
	ChannelMessage m;
	m.id = stringAt(plist, keys::kId);
	m.kind = stringAt(plist, keys::kKind);
	m.pluginUuid = stringAt(plist, keys::kPluginUuid);
	if (m.id.empty() || m.kind.empty() || m.pluginUuid.empty()) {
		return Error::make(ErrorCode::Codec, "The channel message lacks an identifier, a kind, or a plug-in");
	}
	const PlistValue* payload = plist.get(keys::kPreset);
	if (payload == nullptr) {
		return Error::make(ErrorCode::Codec, "The channel message carries no preset");
	}
	m.payload = *payload;
	m.instanceId = stringAt(plist, keys::kInstanceId);
	m.processId = integerAt(plist, keys::kProcessId);
	m.sender = stringAt(plist, keys::kSender);
	m.name = stringAt(plist, keys::kName);
	m.date = integerAt(plist, keys::kDate);
	out = std::move(m);
	return Error::none();
}

// ---- ChannelMailbox -----------------------------------------------------------------------------

ChannelMailbox::ChannelMailbox(std::filesystem::path root) : root_(std::move(root)) {}

std::int64_t ChannelMailbox::now() const
{
	return clock ? clock() : channelNow();
}

std::filesystem::path ChannelMailbox::instancesDirectory() const
{
	return root_ / "Instances";
}

std::filesystem::path ChannelMailbox::inboxDirectory(std::string_view pluginUuid) const
{
	return root_ / "Inbox" / safeName(pluginUuid);
}

std::filesystem::path ChannelMailbox::outboxDirectory() const
{
	return root_ / "Outbox";
}

std::filesystem::path ChannelMailbox::timelineDirectory() const
{
	return root_ / "Timeline";
}

std::filesystem::path ChannelMailbox::presencePath() const
{
	return root_ / (std::string("Companion") + kExtension);
}

Error ChannelMailbox::write(const std::filesystem::path& file, const PlistValue& plist) const
{
	std::error_code ec;
	std::filesystem::create_directories(file.parent_path(), ec);
	if (ec) {
		return Error::make(ErrorCode::Failed, "The channel folder cannot be created").with("path", pathText(file.parent_path()));
	}
	if (Error e = writeSharedFile(file, writePlist(plist))) {
		return Error::make(ErrorCode::Failed, "The channel file cannot be written").with("path", pathText(file)).with("reason", reasonOf(e));
	}
	return Error::none();
}

Error ChannelMailbox::writeInstanceRecord(ChannelInstanceRecord& record) const
{
	if (record.pluginUuid.empty() || record.instanceId.empty()) {
		return Error::make(ErrorCode::Value, "An instance record needs a plug-in UUID and an instance ID");
	}
	record.lastSeen = now();
	return write(instancesDirectory() / (record.recordName() + kExtension), record.toPlist());
}

Error ChannelMailbox::removeInstanceRecord(const ChannelInstanceRecord& record) const
{
	std::error_code ec;
	std::filesystem::remove(instancesDirectory() / (record.recordName() + kExtension), ec);
	return ec ? Error::make(ErrorCode::Failed, "The instance record cannot be removed").with("reason", ec.message()) : Error::none();
}

std::vector<ChannelInstanceRecord> ChannelMailbox::instanceRecords() const
{
	std::vector<ChannelInstanceRecord> out;
	for (const std::filesystem::path& file : plistFiles(instancesDirectory())) {
		PlistValue plist;
		ChannelInstanceRecord record;
		if (readPlistFile(file, plist) && ChannelInstanceRecord::fromPlist(plist, record)) {
			out.push_back(std::move(record));
		}
	}
	std::sort(out.begin(), out.end(), [](const ChannelInstanceRecord& a, const ChannelInstanceRecord& b) { return a.lastSeen != b.lastSeen ? a.lastSeen > b.lastSeen : a.recordName() < b.recordName(); });
	return out;
}

std::vector<ChannelInstanceRecord> ChannelMailbox::instanceRecords(std::string_view pluginUuid) const
{
	std::vector<ChannelInstanceRecord> out = instanceRecords();
	out.erase(std::remove_if(out.begin(), out.end(), [&](const ChannelInstanceRecord& r) { return r.pluginUuid != pluginUuid; }), out.end());
	return out;
}

std::size_t ChannelMailbox::removeStaleInstanceRecords(double seconds) const
{
	const std::int64_t at = now();
	std::size_t removed = 0;
	for (const std::filesystem::path& file : plistFiles(instancesDirectory())) {
		PlistValue plist;
		ChannelInstanceRecord record;
		if (!readPlistFile(file, plist) || !ChannelInstanceRecord::fromPlist(plist, record) || !record.isStaleAfter(seconds, at)) {
			continue;
		}
		// A copied file does not have the name its record gives.
		std::error_code ec;
		if (std::filesystem::remove(file, ec)) {
			++removed;
		}
	}
	return removed;
}

Error ChannelMailbox::writeCompanionPresence(std::string_view identifier, std::string_view version) const
{
	PlistDict dict;
	dict.emplace_back(keys::kIdentifier, PlistValue(std::string(identifier)));
	dict.emplace_back(keys::kVersion, PlistValue(std::string(version)));
	dict.emplace_back(keys::kLastSeen, PlistValue(now()));
	return write(presencePath(), PlistValue(std::move(dict)));
}

std::optional<ChannelPresence> ChannelMailbox::companionPresence() const
{
	PlistValue plist;
	if (!readPlistFile(presencePath(), plist) || plist.tryAs<PlistDict>() == nullptr) {
		return std::nullopt;
	}
	ChannelPresence presence;
	presence.identifier = stringAt(plist, keys::kIdentifier);
	presence.version = stringAt(plist, keys::kVersion);
	presence.lastSeen = integerAt(plist, keys::kLastSeen);
	return presence;
}

bool ChannelMailbox::isCompanionPresent(double seconds) const
{
	const std::optional<ChannelPresence> presence = companionPresence();
	return presence && !isApartBy(seconds, now(), presence->lastSeen);
}

Error ChannelMailbox::post(const std::filesystem::path& directory, ChannelMessage& message, ChannelMessage* out) const
{
	message.id = makeUuid();
	message.date = now();
	message.path = directory / (message.id + kExtension);
	if (Error e = write(message.path, message.toPlist())) {
		return e;
	}
	if (out != nullptr) {
		*out = message;
	}
	return Error::none();
}

Error ChannelMailbox::enqueue(const PlistValue& payload, std::string_view pluginUuid, std::string_view instanceId, std::int64_t processId, std::string_view sender, std::string_view name, ChannelMessage* out) const
{
	if (pluginUuid.empty()) {
		return Error::make(ErrorCode::Value, "A channel message needs a plug-in UUID");
	}
	ChannelMessage message;
	message.kind = std::string(kChannelMessageApply);
	message.pluginUuid = std::string(pluginUuid);
	message.instanceId = std::string(instanceId);
	message.processId = instanceId.empty() ? 0 : processId;
	message.sender = std::string(sender);
	message.name = std::string(name);
	message.payload = payload;
	return post(inboxDirectory(pluginUuid), message, out);
}

std::vector<ChannelMessage> ChannelMailbox::messagesIn(const std::filesystem::path& directory) const
{
	std::vector<ChannelMessage> out;
	for (const std::filesystem::path& file : plistFiles(directory)) {
		PlistValue plist;
		ChannelMessage message;
		if (readPlistFile(file, plist) && ChannelMessage::fromPlist(plist, message).ok()) {
			message.path = file;
			out.push_back(std::move(message));
		}
	}
	sortOldestFirst(out);
	return out;
}

std::vector<ChannelMessage> ChannelMailbox::inbox(std::string_view pluginUuid, std::string_view instanceId, std::int64_t processId) const
{
	std::vector<ChannelMessage> out = inbox(pluginUuid);
	out.erase(std::remove_if(out.begin(), out.end(),
	                         [&](const ChannelMessage& m) { return m.addressed() && (m.instanceId != instanceId || (m.processId != 0 && m.processId != processId)); }),
	          out.end());
	return out;
}

std::vector<ChannelMessage> ChannelMailbox::inbox(std::string_view pluginUuid) const
{
	std::vector<ChannelMessage> out = messagesIn(inboxDirectory(pluginUuid));
	out.erase(std::remove_if(out.begin(), out.end(), [&](const ChannelMessage& m) { return m.pluginUuid != pluginUuid || m.kind != kChannelMessageApply; }), out.end());
	return out;
}

Error ChannelMailbox::publish(const PlistValue& payload, std::string_view pluginUuid, std::string_view instanceId, std::string_view name, ChannelMessage* out) const
{
	if (pluginUuid.empty()) {
		return Error::make(ErrorCode::Value, "A channel message needs a plug-in UUID");
	}
	ChannelMessage message;
	message.kind = std::string(kChannelMessageExport);
	message.pluginUuid = std::string(pluginUuid);
	message.instanceId = std::string(instanceId);
	message.processId = currentProcessId();
	message.sender = std::string(pluginUuid);
	message.name = std::string(name);
	message.payload = payload;
	return post(outboxDirectory(), message, out);
}

std::vector<ChannelMessage> ChannelMailbox::outbox() const
{
	std::vector<ChannelMessage> out = messagesIn(outboxDirectory());
	out.erase(std::remove_if(out.begin(), out.end(), [](const ChannelMessage& m) { return m.kind != kChannelMessageExport; }), out.end());
	return out;
}

Error ChannelMailbox::remove(const ChannelMessage& message) const
{
	if (message.path.empty()) {
		return Error::make(ErrorCode::Value, "The channel message has no file");
	}
	std::error_code ec;
	std::filesystem::remove(message.path, ec);
	return ec ? Error::make(ErrorCode::Failed, "The channel message cannot be removed").with("reason", ec.message()) : Error::none();
}

std::size_t ChannelMailbox::removeStaleBroadcasts(std::string_view pluginUuid, double seconds) const
{
	if (seconds <= 0) {
		return 0;
	}
	const std::int64_t at = now();
	std::size_t removed = 0;
	for (const ChannelMessage& message : inbox(pluginUuid)) {
		if (!message.addressed() && isApartBy(seconds, at, message.date) && remove(message).ok()) {
			++removed;
		}
	}
	return removed;
}

std::size_t ChannelMailbox::removeAllMessages() const
{
	std::size_t removed = 0;
	std::vector<std::filesystem::path> folders{outboxDirectory()};
	std::error_code ec;
	for (std::filesystem::directory_iterator it(root_ / "Inbox", ec), end; !ec && it != end; it.increment(ec)) {
		std::error_code typeError;
		if (it->is_directory(typeError)) {
			folders.push_back(it->path());
		}
	}
	for (const std::filesystem::path& folder : folders) {
		for (const std::filesystem::path& file : plistFiles(folder)) {
			std::error_code removeError;
			if (std::filesystem::remove(file, removeError)) {
				++removed;
			}
		}
	}
	return removed;
}

// ---- Timeline size ---------------------------------------------------------------------------

std::string ChannelTimelineSize::stem() const
{
	return std::to_string(processId) + "-" + std::to_string(width) + "x" + std::to_string(height);
}

bool ChannelTimelineSize::fromStem(std::string_view stem, ChannelTimelineSize& out)
{
	const auto number = [](std::string_view text, auto& value) {
		const char* end = text.data() + text.size();
		const auto result = std::from_chars(text.data(), end, value);
		return result.ec == std::errc() && result.ptr == end && !text.empty() && value > 0;
	};
	const std::size_t dash = stem.find('-');
	const std::size_t cross = stem.find('x', dash == std::string_view::npos ? 0 : dash);
	if (dash == std::string_view::npos || cross == std::string_view::npos) {
		return false;
	}
	ChannelTimelineSize size;
	if (!number(stem.substr(0, dash), size.processId) || !number(stem.substr(dash + 1, cross - dash - 1), size.width) || !number(stem.substr(cross + 1), size.height)) {
		return false;
	}
	out = size;
	return true;
}

namespace {

struct TimelineFile {
	std::filesystem::path path;
	ChannelTimelineSize size;
	std::filesystem::file_time_type written;
};

std::vector<TimelineFile> timelineFiles(const std::filesystem::path& directory)
{
	std::vector<TimelineFile> out;
	std::error_code ec;
	for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
		std::error_code fileError;
		TimelineFile file;
		file.path = it->path();
		if (!it->is_regular_file(fileError) || !ChannelTimelineSize::fromStem(pathText(file.path.stem()), file.size)) {
			continue;
		}
		file.written = it->last_write_time(fileError);
		if (!fileError) {
			out.push_back(std::move(file));
		}
	}
	// Newest first; the name breaks a tie, so every reader picks the same file.
	std::sort(out.begin(), out.end(), [](const TimelineFile& a, const TimelineFile& b) { return a.written != b.written ? a.written > b.written : a.path.filename() < b.path.filename(); });
	return out;
}

void removeOlderStatements(const std::vector<TimelineFile>& files, std::int64_t processId, const std::filesystem::path& keep)
{
	for (const TimelineFile& file : files) {
		if (file.size.processId == processId && file.path != keep) {
			std::error_code ec;
			std::filesystem::remove(file.path, ec);
		}
	}
}

}  // namespace

Error ChannelMailbox::writeTimelineSize(const ChannelTimelineSize& size) const
{
	ChannelTimelineSize check;
	if (!ChannelTimelineSize::fromStem(size.stem(), check)) {
		return Error::make(ErrorCode::Value, "A timeline size needs a process and a positive width and height");
	}
	std::error_code ec;
	std::filesystem::create_directories(timelineDirectory(), ec);
	const std::filesystem::path file = timelineDirectory() / (size.stem() + ".size");
	std::ofstream out(file, std::ios::binary | std::ios::trunc);
	if (!out) {
		return Error::make(ErrorCode::Failed, "The timeline size cannot be written").with("path", pathText(file));
	}
	out.close();
	// Touch the file, so a statement equal to the last one still becomes the newest.
	std::filesystem::last_write_time(file, std::filesystem::file_time_type::clock::now(), ec);
	removeOlderStatements(timelineFiles(timelineDirectory()), size.processId, file);
	return Error::none();
}

std::optional<ChannelTimelineSize> ChannelMailbox::timelineSize(std::int64_t processId) const
{
	const std::vector<TimelineFile> files = timelineFiles(timelineDirectory());
	for (const TimelineFile& file : files) {
		if (file.size.processId == processId) {
			removeOlderStatements(files, processId, file.path);
			return file.size;
		}
	}
	return std::nullopt;
}

std::size_t ChannelMailbox::removeStaleTimelineSizes(double seconds) const
{
	const auto now = std::filesystem::file_time_type::clock::now();
	const auto limit = std::chrono::duration_cast<std::filesystem::file_time_type::duration>(std::chrono::duration<double>(seconds));
	const std::int64_t self = currentProcessId();
	std::size_t removed = 0;
	for (const TimelineFile& file : timelineFiles(timelineDirectory())) {
		std::error_code ec;
		if (file.size.processId != self && now - file.written > limit && std::filesystem::remove(file.path, ec)) {
			++removed;
		}
	}
	return removed;
}

std::string_view channelStatusText(ChannelLinkStatus status) noexcept
{
	switch (status) {
	case ChannelLinkStatus::Connected:
		return "Companion link: connected";
	case ChannelLinkStatus::Idle:
		return "Companion link: ready; no companion present";
	case ChannelLinkStatus::Unavailable:
		break;
	}
	return "Companion link: unavailable (the channel folder cannot be written)";
}

OFXGRIP_NAMESPACE_END
