// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InstanceChannel.hpp
	@brief The mailbox between live plug-in instances and a companion process: instance records,
	       a companion presence record, an inbox per plug-in, and an outbox.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripWorkflowMailbox` for OpenFX. An OpenFX
	plug-in runs inside the host process without a sandbox, so the mailbox is a folder that every
	OfxGrip plug-in of the user shares (`PathService::channelDirectory`). The folder holds:

	- `Instances/`: one record per live instance, which tells a companion what it can address;
	- `Companion.plist`: the companion's presence, refreshed while it runs;
	- `Inbox/<plug-in UUID>/`: presets a companion drops for the plug-in's instances to apply;
	- `Outbox/`: presets an instance published for a companion.

	A message carries a property-list value that the mailbox stores and returns without reading
	it. The relay (`ChannelRelay.hpp`) puts a preset's `.fxpreset` dictionary there, where FxGrip's
	message carries an FCPXML document. Every file is an XML property list written to a temporary name and renamed,
	so a reader never sees a partial write. A reader skips files it cannot parse. The mailbox
	holds no state beyond its root and clock, so any thread may call it, and several processes
	may share one folder.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Plist.hpp>
#include <ofxgrip/core/Types.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The message kind for a preset a companion asks instances to apply. */
inline constexpr std::string_view kChannelMessageApply = "apply";
/*! The message kind for a preset an instance published for a companion. */
inline constexpr std::string_view kChannelMessageExport = "export";

/*! The OpenFX name of the hidden integer a companion changes to wake an instance. */
inline constexpr const char* kChannelNudgeParameterKey = "ofxgrip_channel";
/*! The nudge integer counts up and wraps at this modulus. */
inline constexpr int kChannelNudgeModulus = 1000000;

/*! Milliseconds since the Unix epoch. */
std::int64_t channelNow();
/*! The running process's identifier. */
std::int64_t currentProcessId();

/*! A host timeline's frame size, which a companion states in the channel so instances that
    see a reduced size learn the full one (Q-RESOLVE-041). Introduced in OfxGrip 0.5.0.

    The size travels in a file name, `<processId>-<width>x<height>.<any extension>`, in the
    mailbox's `Timeline` folder. A Resolve menu script has no file library, but
    `Timeline:Export` writes a file at a path the script names, so the script exports a small
    EDL under that name (`ChannelNudge.hpp`). The file's content is never read. */
struct ChannelTimelineSize {
	std::int64_t processId{0};
	int width{0};
	int height{0};

	/*! The file stem `<processId>-<width>x<height>`. */
	std::string stem() const;
	/*! Reads a file stem. False unless the process and both sizes are positive. */
	static bool fromStem(std::string_view stem, ChannelTimelineSize& out);
	friend bool operator==(const ChannelTimelineSize&, const ChannelTimelineSize&) = default;
};

/*! One live plug-in instance, as a companion sees it. */
struct ChannelInstanceRecord {
	std::string pluginUuid;
	std::string pluginId;        /*!< The OpenFX identifier. */
	std::string pluginName;
	std::string pluginVersion;
	std::string instanceId;      /*!< Unique per instance within its process. */
	std::int64_t processId{0};
	std::string hostName;        /*!< The host's `kOfxPropName`. */
	std::string hostVersion;
	Time timelineIn{0};          /*!< The first frame of the effect's time bounds. */
	Time timelineOut{0};         /*!< The last frame of the effect's time bounds. */
	double frameRate{0};
	std::int64_t lastSeen{0};    /*!< Milliseconds since the epoch at the last refresh. */

	PlistValue toPlist() const;
	/*! Reads a record. Returns false when the dictionary lacks a plug-in UUID or an instance ID. */
	static bool fromPlist(const PlistValue& plist, ChannelInstanceRecord& out);
	/*! The file name stem: the process identifier and the instance ID. */
	std::string recordName() const;
	/*! Whether the record was last refreshed more than `seconds` before `now`, or more than that after it. */
	bool isStaleAfter(double seconds, std::int64_t now) const;
	bool operator==(const ChannelInstanceRecord&) const = default;
};

/*! A companion's presence record. */
struct ChannelPresence {
	std::string identifier;      /*!< The companion's identifier, such as its bundle identifier. */
	std::string version;
	std::int64_t lastSeen{0};
};

/*! One message in an inbox or the outbox. */
struct ChannelMessage {
	std::string id;              /*!< A UUID. */
	std::string kind;            /*!< `kChannelMessageApply` or `kChannelMessageExport`. */
	std::string pluginUuid;      /*!< The plug-in the message is for or from. */
	std::string instanceId;      /*!< The instance it is for or from; empty addresses every instance. */
	std::int64_t processId{0};   /*!< With `instanceId`, the process of the addressed instance; 0 for any. */
	std::string sender;
	std::string name;
	std::int64_t date{0};        /*!< Milliseconds since the epoch. */
	PlistValue payload;          /*!< What the sender put in it. `channelPreset` reads a preset. */
	std::filesystem::path path;  /*!< The message file. Not written to the file. */

	/*! Whether the message addresses one instance. */
	bool addressed() const noexcept { return !instanceId.empty(); }
	PlistValue toPlist() const;
	static Error fromPlist(const PlistValue& plist, ChannelMessage& out);
};

/*! How far the link to a companion reaches. */
enum class ChannelLinkStatus : std::uint8_t {
	Unavailable = 0,  /*!< No mailbox, or its folder cannot be written. */
	Idle,             /*!< The mailbox works; no companion refreshed its presence recently. */
	Connected,        /*!< A companion refreshed its presence within the presence window. */
};
/*! The status as a sentence for the user. Introduced in OfxGrip 0.5.0. */
std::string_view channelStatusText(ChannelLinkStatus status) noexcept;

/*! The files a set of instances and a companion share. */
class ChannelMailbox {
public:
	/*! A mailbox over a root folder, created on the first write. */
	explicit ChannelMailbox(std::filesystem::path root);

	const std::filesystem::path& root() const noexcept { return root_; }
	/*! The clock the mailbox stamps records and messages with, in milliseconds since the epoch.
	    `channelNow` by default. */
	std::function<std::int64_t()> clock;

	/*! Writes a record, stamping `lastSeen` with the clock. */
	Error writeInstanceRecord(ChannelInstanceRecord& record) const;
	Error removeInstanceRecord(const ChannelInstanceRecord& record) const;
	/*! Every record, most recently refreshed first. */
	std::vector<ChannelInstanceRecord> instanceRecords() const;
	/*! The records of one plug-in, most recently refreshed first. */
	std::vector<ChannelInstanceRecord> instanceRecords(std::string_view pluginUuid) const;
	/*! Removes records not refreshed within `seconds`. Returns the count removed. */
	std::size_t removeStaleInstanceRecords(double seconds) const;

	/*! Writes the companion's presence, stamped with the clock. */
	Error writeCompanionPresence(std::string_view identifier, std::string_view version) const;
	std::optional<ChannelPresence> companionPresence() const;
	/*! Whether a companion refreshed its presence within `seconds`. A time further ahead than that is not one. */
	bool isCompanionPresent(double seconds) const;

	/*! Drops a payload in a plug-in's inbox for one instance, or for every instance when
	    `instanceId` is empty. `processId` narrows an addressed message to one process. */
	Error enqueue(const PlistValue& payload, std::string_view pluginUuid, std::string_view instanceId, std::int64_t processId, std::string_view sender, std::string_view name, ChannelMessage* out = nullptr) const;
	/*! The inbox messages for an instance: those addressed to it and those for every instance,
	    oldest first. */
	std::vector<ChannelMessage> inbox(std::string_view pluginUuid, std::string_view instanceId, std::int64_t processId) const;
	/*! Every inbox message of a plug-in, oldest first. */
	std::vector<ChannelMessage> inbox(std::string_view pluginUuid) const;
	/*! Publishes a payload from an instance to the outbox. */
	Error publish(const PlistValue& payload, std::string_view pluginUuid, std::string_view instanceId, std::string_view name, ChannelMessage* out = nullptr) const;
	/*! The outbox messages, oldest first. */
	std::vector<ChannelMessage> outbox() const;
	/*! Removes a message file. A file already gone is not an error. */
	Error remove(const ChannelMessage& message) const;
	/*! Removes a plug-in's messages for every instance that are older than `seconds`, or dated further
	    ahead than that. 0 removes none.
	    Returns the count removed. Introduced in OfxGrip 0.5.0. */
	std::size_t removeStaleBroadcasts(std::string_view pluginUuid, double seconds) const;
	/*! Removes every inbox and outbox message. Returns the count removed. */
	std::size_t removeAllMessages() const;

	/*! States a host timeline's size for the instances of one process. Writes an empty file
	    named for the size, replacing any earlier statement of that process. */
	Error writeTimelineSize(const ChannelTimelineSize& size) const;
	/*! The size most recently stated for a process (by file time), or none. Removes the older
	    statements of that process. */
	std::optional<ChannelTimelineSize> timelineSize(std::int64_t processId) const;
	/*! Removes the statements of other processes older than `seconds`. Returns the count
	    removed. */
	std::size_t removeStaleTimelineSizes(double seconds) const;

	std::filesystem::path instancesDirectory() const;
	std::filesystem::path inboxDirectory(std::string_view pluginUuid) const;
	std::filesystem::path outboxDirectory() const;
	std::filesystem::path presencePath() const;
	std::filesystem::path timelineDirectory() const;

private:
	std::int64_t now() const;
	Error write(const std::filesystem::path& file, const PlistValue& plist) const;
	std::vector<ChannelMessage> messagesIn(const std::filesystem::path& directory) const;
	Error post(const std::filesystem::path& directory, ChannelMessage& message, ChannelMessage* out) const;

	std::filesystem::path root_;
};

OFXGRIP_NAMESPACE_END
