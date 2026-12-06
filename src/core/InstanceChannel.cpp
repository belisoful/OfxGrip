// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/InstanceChannel.hpp>

#include <ofxgrip/core/SharedFile.hpp>

#include <algorithm>
#include <chrono>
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
constexpr const char* kTemporarySuffix = ".tmp";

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
	return static_cast<double>(now - lastSeen) > seconds * 1000.0;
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
	dict.emplace_back(keys::kPreset, preset.toPlist());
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
	const PlistValue* preset = plist.get(keys::kPreset);
	if (preset == nullptr) {
		return Error::make(ErrorCode::Codec, "The channel message carries no preset");
	}
	if (Error e = Preset::fromPlist(*preset, m.preset)) {
		return e;
	}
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

std::filesystem::path ChannelMailbox::presencePath() const
{
	return root_ / (std::string("Companion") + kExtension);
}

Error ChannelMailbox::write(const std::filesystem::path& file, const PlistValue& plist) const
{
	std::error_code ec;
	std::filesystem::create_directories(file.parent_path(), ec);
	if (ec) {
		return Error::make(ErrorCode::Failed, "The channel folder cannot be created").with("path", file.parent_path().string());
	}
	const std::filesystem::path temporary = file.parent_path() / (file.filename().string() + "." + Preset::makeUuid() + kTemporarySuffix);
	{
		std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
		if (!out) {
			return Error::make(ErrorCode::Failed, "The channel file cannot be written").with("path", temporary.string());
		}
		out << writePlist(plist);
		if (!out) {
			out.close();
			std::filesystem::remove(temporary, ec);
			return Error::make(ErrorCode::Failed, "The channel file cannot be written").with("path", temporary.string());
		}
	}
	if (Error e = replaceFile(temporary, file)) {
		std::error_code ignored;
		std::filesystem::remove(temporary, ignored);
		return Error::make(ErrorCode::Failed, "The channel file cannot be replaced").with("path", file.string()).with("reason", reasonOf(e));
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
	for (const ChannelInstanceRecord& record : instanceRecords()) {
		if (record.isStaleAfter(seconds, at) && removeInstanceRecord(record).ok()) {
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
	return presence && static_cast<double>(now() - presence->lastSeen) <= seconds * 1000.0;
}

Error ChannelMailbox::post(const std::filesystem::path& directory, ChannelMessage& message, ChannelMessage* out) const
{
	message.id = Preset::makeUuid();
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

Error ChannelMailbox::enqueue(const Preset& preset, std::string_view pluginUuid, std::string_view instanceId, std::int64_t processId, std::string_view sender, std::string_view name, ChannelMessage* out) const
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
	message.preset = preset;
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

Error ChannelMailbox::publish(const Preset& preset, std::string_view pluginUuid, std::string_view instanceId, std::string_view name, ChannelMessage* out) const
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
	message.preset = preset;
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

OFXGRIP_NAMESPACE_END
