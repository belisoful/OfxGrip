// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/HostInstance.hpp>

#include <ofxgrip/core/PathText.hpp>
#include <ofxgrip/ofx/api/ResolveExtensions.hpp>
#include <ofxgrip/ofx/api/SuiteApi.hpp>
#include <ofxgrip/ofx/effect/FileLogger.hpp>
#include <ofxgrip/ofx/effect/InstanceStateCodec.hpp>

#include "ofxColour.h"
#include "ofxImageEffect.h"
#include "ofxParam.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;  // NOLINT(bugprone-reserved-identifier)
#endif

#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <system_error>
#include <tuple>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

/*! The blobs of the hidden state parameter. */
class InstanceState final : public PersistenceService {
public:
	explicit InstanceState(HostInstance& host) : host_(host) {}
	Error store(std::string_view key, const Bytes& data) override
	{
		{
			std::lock_guard<std::mutex> lock(mutex_);
			blobs_[std::string(key)] = data;
			dirty_ = true;
		}
		host_.requestSync();
		return Error::none();
	}
	Error load(std::string_view key, Bytes& out) override
	{
		std::lock_guard<std::mutex> lock(mutex_);
		auto it = blobs_.find(std::string(key));
		if (it == blobs_.end()) {
			return Error::make(ErrorCode::NotFound, "No stored blob").with("key", std::string(key));
		}
		out = it->second;
		return Error::none();
	}
	Error remove(std::string_view key) override
	{
		{
			std::lock_guard<std::mutex> lock(mutex_);
			if (blobs_.erase(std::string(key)) == 0) {
				return Error::none();
			}
			dirty_ = true;
		}
		host_.requestSync();
		return Error::none();
	}
	std::vector<std::string> keys() override
	{
		std::lock_guard<std::mutex> lock(mutex_);
		std::vector<std::string> out;
		for (const auto& [k, v] : blobs_) {
			out.push_back(k);
		}
		return out;
	}
	Error commit() override
	{
		OfxParamHandle parameter = nullptr;
		std::string text;
		std::uint64_t generation = 0;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			// A repeat waits for the sync, so an edit's undo step holds no write of an unchanged state.
			const bool repeating = !dirty_ && repeat_ && HostInstance::threadPhase() == Phase::SyncPrivateData;
			if (!dirty_ && !repeating) {
				return Error::none();
			}
			parameter = parameter_;
			if (parameter == nullptr) {
				return Error::make(ErrorCode::NotFound, "The instance state parameter is not bound");
			}
			if (!host_.canWrite()) {
				// The write waits for the next phase that allows it; the state stays dirty.
				return Error::none();
			}
			text = encodeInstanceState(blobs_);
			dirty_ = false;
			repeat_ = false;
			generation = ++commits_;
		}
		// Q-RESOLVE-039: the host can deliver instanceChanged inside this call, on this thread,
		// and that action commits again. The mutex is free across it.
		const HostInstance::WriteScope writing(host_, kParameterIdInstanceState);
		const OfxStatus status = host_.suites().parameter->paramSetValue(parameter, text.c_str());
		if (Error e = statusToError(status, "paramSetValue(state)")) {
			std::lock_guard<std::mutex> lock(mutex_);
			dirty_ = true;
			return e;
		}
		bool raced = false;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			// A commit that started during this write may have finished before it, so the host may
			// hold the older text.
			raced = commits_ != generation;
			dirty_ = dirty_ || raced;
		}
		if (raced) {
			host_.requestSync();
		} else if (host_.losesStateWrites()) {
			wrote(std::move(text));
		} else if (HostInstance::threadPhase() == Phase::None && host_.profile().has(Quirk::OutsideWritesNotSaved)) {
			// Q-RESOLVE-047: the sync writes the state again, inside an action.
			{
				std::lock_guard<std::mutex> lock(mutex_);
				repeat_ = true;
			}
			host_.requestSync();
		}
		return Error::none();
	}
	/*! Whether the host's copy went back to an older state of this instance, or to none. The next
	    sync writes the state again. A state the instance never held came from the host, and stays. */
	bool wasReverted()
	{
		OfxParamHandle parameter = nullptr;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			if (parameter_ == nullptr || blobs_.empty()) {
				return false;
			}
			parameter = parameter_;
		}
		char* read = nullptr;
		if (host_.suites().parameter->paramGetValue(parameter, &read) != kOfxStatOK) {
			return false;
		}
		const std::string_view held = read == nullptr ? std::string_view() : std::string_view(read);
		std::lock_guard<std::mutex> lock(mutex_);
		if (held == written_) {
			return false;
		}
		const bool reverted = held.empty() || earlier_.count(std::hash<std::string_view>{}(held)) != 0;
		repeat_ = reverted;
		return reverted;
	}
	void loadFrom(OfxParamHandle parameter)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		parameter_ = parameter;
		if (parameter == nullptr) {
			return;
		}
		char* text = nullptr;
		if (host_.suites().parameter->paramGetValue(parameter, &text) != kOfxStatOK || text == nullptr) {
			return;
		}
		if (host_.losesStateWrites()) {
			written_ = text;
		}
		if (!decodeInstanceState(text, blobs_)) {
			host_.log().warning("The stored instance state is unreadable and was discarded");
			blobs_.clear();
		}
		dirty_ = false;
	}

private:
	HostInstance& host_;
	OfxParamHandle parameter_{nullptr};
	std::mutex mutex_;
	std::map<std::string, Bytes> blobs_;
	bool dirty_{false};
	std::uint64_t commits_{0};

	// Q-RESOLVE-042: Resolve can drop a write from the project while the instance reads it back.
	// Only the write of the sync before a save is known to last, and a sync has no reason. So each
	// sync writes the state again, up to a limit that keeps a host that saves after every write from
	// going around for ever.
	static constexpr int kMaxRepeats = 8;
	void wrote(std::string text)
	{
		{
			std::lock_guard<std::mutex> lock(mutex_);
			if (text != written_) {
				if (!written_.empty()) {
					earlier_.insert(std::hash<std::string_view>{}(written_));
				}
				written_ = std::move(text);
				repeats_ = 0;
			}
			host_.log().info("Instance state written during " + std::string(toString(HostInstance::threadPhase())) + ": " + std::to_string(written_.size()) + " characters, repeat " + std::to_string(repeats_));
			if (repeats_ == kMaxRepeats) {
				return;
			}
			++repeats_;
			repeat_ = true;
		}
		host_.repeatSync_ = true;
	}
	bool repeat_{false};
	int repeats_{0};
	std::string written_;             /*!< The last text read or written. */
	std::set<std::size_t> earlier_;   /*!< The hashes of the texts before it. */
};

/*! The last text sent, shared by every plug-in of the bundle, because the host may compare them all. */
struct LastMessage {
	std::mutex mutex;
	std::string text;
};
LastMessage& lastMessage()
{
	static LastMessage last;
	return last;
}

class HostFeedback final : public FeedbackService {
public:
	explicit HostFeedback(HostInstance& host) : host_(host) {}
	Error message(MessageKind kind, std::string_view id, std::string_view text) override { return send(kind, id, distinct(text)); }
	Error setPersistentMessage(MessageKind kind, std::string_view id, std::string_view text) override
	{
		const Suites& s = host_.suites();
		// Q-RESOLVE-007: the V2 suite is used only when every pointer is non-null and the host is
		// not in the known-bad range.
		if (s.messageV2Usable() && !host_.profile().has(Quirk::MessageSuiteV2Broken)) {
			const std::string idText(id);
			const std::string body(text);
			return statusToError(s.messageV2->setPersistentMessage(host_.handle(), kindName(kind), idText.c_str(), "%s", body.c_str()), "setPersistentMessage");
		}
		return send(kind, id, std::string(text));
	}
	Error clearPersistentMessage() override
	{
		const Suites& s = host_.suites();
		if (s.messageV2Usable() && !host_.profile().has(Quirk::MessageSuiteV2Broken)) {
			return statusToError(s.messageV2->clearPersistentMessage(host_.handle()), "clearPersistentMessage");
		}
		return Error::none();
	}
	bool abortRequested() override
	{
		const Suites& s = host_.suites();
		return s.imageEffect->abort != nullptr && s.imageEffect->abort(host_.handle()) != 0;
	}
	Error progressStart(std::string_view label) override
	{
		const Suites& s = host_.suites();
		const std::string text(label);
		if (s.progressV2 != nullptr && s.progressV2->progressStart != nullptr) {
			return statusToError(s.progressV2->progressStart(host_.handle(), text.c_str(), "ofxgrip.progress"), "progressStart");
		}
		if (s.progressV1 != nullptr && s.progressV1->progressStart != nullptr) {
			return statusToError(s.progressV1->progressStart(host_.handle(), text.c_str()), "progressStart");
		}
		return Error::none();
	}
	/*! The host answers no when the user pressed Cancel. */
	static Error progressAnswer(OfxStatus status) { return status == kOfxStatReplyNo ? Error::cancelled() : statusToError(status, "progressUpdate"); }
	Error progressUpdate(double fraction) override
	{
		const Suites& s = host_.suites();
		if (s.progressV2 != nullptr && s.progressV2->progressUpdate != nullptr) {
			return progressAnswer(s.progressV2->progressUpdate(host_.handle(), fraction));
		}
		if (s.progressV1 != nullptr && s.progressV1->progressUpdate != nullptr) {
			return progressAnswer(s.progressV1->progressUpdate(host_.handle(), fraction));
		}
		return Error::none();
	}
	Error progressEnd() override
	{
		const Suites& s = host_.suites();
		if (s.progressV2 != nullptr && s.progressV2->progressEnd != nullptr) {
			return statusToError(s.progressV2->progressEnd(host_.handle()), "progressEnd");
		}
		if (s.progressV1 != nullptr && s.progressV1->progressEnd != nullptr) {
			return statusToError(s.progressV1->progressEnd(host_.handle()), "progressEnd");
		}
		return Error::none();
	}

private:
	/*! The text to send. A host that does not show the text it showed last gets a repeated one with a
	    space at its end (Q-RESOLVE-055). A render keeps the host's rule, or each frame that fails
	    would open a window. */
	std::string distinct(std::string_view text) const
	{
		std::string out(text);
		if (!host_.profile().has(Quirk::RepeatedMessageNotShown) || HostInstance::threadPhase() == Phase::Render) {
			return out;
		}
		LastMessage& last = lastMessage();
		const std::lock_guard<std::mutex> lock(last.mutex);
		if (out == last.text) {
			out += ' ';
		}
		last.text = out;
		return out;
	}
	Error send(MessageKind kind, std::string_view id, const std::string& body)
	{
		if (kind == MessageKind::Error && host_.profile().has(Quirk::ErrorMessageTextHidden) && HostInstance::threadPhase() != Phase::Render) {
			// The host would open a window that only says the effect failed (Q-RESOLVE-066).
			kind = MessageKind::Message;
		}
		const std::string idText(id);
		if (host_.profile().has(Quirk::FusionPageShowsNoMessage) && host_.resolvePage() == resolve::kPageFusion) {
			// The host answers OK and shows nothing (Q-RESOLVE-056).
			host_.log().info("Message: " + body);
		}
		const Suites& s = host_.suites();
		if (s.messageV1 != nullptr && s.messageV1->message != nullptr) {
			const OfxStatus status = s.messageV1->message(host_.handle(), kindName(kind), idText.c_str(), "%s", body.c_str());
			if (kind == MessageKind::Question) {
				return status == kOfxStatReplyYes ? Error::none() : Error::make(ErrorCode::Value, "No");
			}
			return statusToError(status, "message");
		}
		host_.log().info(body);
		return Error::none();
	}
	static const char* kindName(MessageKind kind) noexcept
	{
		switch (kind) {
		case MessageKind::Log: return kOfxMessageLog;
		case MessageKind::Message: return kOfxMessageMessage;
		case MessageKind::Warning: return kOfxMessageWarning;
		case MessageKind::Error: return kOfxMessageError;
		case MessageKind::Question: return kOfxMessageQuestion;
		}
		return kOfxMessageMessage;
	}
	HostInstance& host_;
};

class HostTime final : public TimeService {
public:
	explicit HostTime(HostInstance& host) : host_(host) {}
	Time currentTime() override
	{
		const Suites& s = host_.suites();
		double t = 0;
		if (s.timeLine != nullptr && s.timeLine->getTime != nullptr && s.timeLine->getTime(host_.handle(), &t) == kOfxStatOK) {
			return t;
		}
		return host_.changeTime();
	}
	std::pair<Time, Time> timeBounds() override
	{
		const Suites& s = host_.suites();
		double first = 0;
		double last = 0;
		if (s.timeLine != nullptr && s.timeLine->getTimeBounds != nullptr && s.timeLine->getTimeBounds(host_.handle(), &first, &last) == kOfxStatOK) {
			return {first, last};
		}
		const std::vector<double> range = host_.properties().getDoubles(kOfxImageEffectPropFrameRange);
		if (range.size() == 2) {
			return {range[0], range[1]};
		}
		return {0.0, 0.0};
	}
	double frameRate() override { return host_.properties().getDouble(kOfxImageEffectPropFrameRate, 24.0, 0); }
	Point2D projectSize() override
	{
		const double k = host_.canonicalScale();
		const Point2D size = host_.projectSize();
		return {size.x * k, size.y * k};
	}
	bool resetProjectReference() override { return host_.resetProjectReference(); }
	Error movePlayhead(Time time) override
	{
		const TimeLineApiV1 timeline(host_.suites());
		return timeline.available() ? timeline.goTo(host_.handle(), time) : TimeService::movePlayhead(time);
	}
	Point2D projectOffset() override
	{
		const double k = host_.canonicalScale();
		const Point2D offset = host_.projectOffset();
		return {offset.x * k, offset.y * k};
	}
	double projectPixelAspect() override
	{
		const double par = host_.properties().getDouble(kOfxImageEffectPropProjectPixelAspectRatio, 1.0, 0);
		return par > 0.0 ? par : 1.0;  // Q-OFX-ANY-017
	}
	Time effectDuration() override
	{
		const std::optional<double> duration = host_.properties().getDouble(kOfxImageEffectInstancePropEffectDuration);
		if (duration.has_value() && *duration > 0.0) {
			return *duration;
		}
		return TimeService::effectDuration();
	}
	ClipTiming clipTiming(std::string_view clip) override
	{
		ClipTiming result;
		result.name = std::string(clip);
		if (host_.clipHandle(clip) == nullptr) {
			return result;
		}
		const PropertySet props = host_.clipProperties(clip);
		result.connected = props.getInt(kOfxImageClipPropConnected, 0, 0) != 0;
		const std::vector<double> range = props.getDoubles(kOfxImageEffectPropFrameRange);
		if (range.size() == 2) {
			result.first = range[0];
			result.last = range[1];
		}
		result.frameRate = props.getDouble(kOfxImageEffectPropFrameRate, 0.0, 0);
		// Q-RESOLVE-040: the Fusion page states no rate and a range of 0..0. The timeline's range stands in.
		if (result.connected && result.frameRate == 0.0 && result.first == 0.0 && result.last == 0.0 && host_.profile().has(Quirk::ClipTimingIncomplete)) {
			std::tie(result.first, result.last) = timeBounds();
		}
		std::vector<double> unmapped = props.getDoubles(kOfxImageEffectPropUnmappedFrameRange);
		// Q-RESOLVE-040: the Edit page states an unmapped range of 0..0 beside the real range.
		const bool unmappedUnstated = unmapped.size() == 2 && unmapped[0] == 0.0 && unmapped[1] == 0.0 && (result.first != 0.0 || result.last != 0.0);
		if (unmappedUnstated && host_.profile().has(Quirk::ClipTimingIncomplete)) {
			unmapped.clear();
		}
		if (unmapped.size() == 2) {
			result.unmappedFirst = unmapped[0];
			result.unmappedLast = unmapped[1];
		} else {
			result.unmappedFirst = result.first;
			result.unmappedLast = result.last;
		}
		result.unmappedFrameRate = props.getDouble(kOfxImageEffectPropUnmappedFrameRate, result.frameRate, 0);
		parseOfxField(props.getString(kOfxImageClipPropFieldOrder, std::string(kOfxImageFieldNone), 0), result.fieldOrder);
		return result;
	}

private:
	HostInstance& host_;
};

class HostPaths final : public PathService {
public:
	explicit HostPaths(HostInstance& host) : host_(host) {}
	std::filesystem::path cacheDirectory() override { return defaultCacheDirectory(host_.pluginId()); }
	std::filesystem::path userSupportDirectory() override { return defaultUserSupportDirectory(host_.pluginId()); }
	std::filesystem::path logDirectory() override { return defaultLogDirectory(); }
	std::filesystem::path channelDirectory() override { return defaultChannelDirectory(); }
	bool openUrl(std::string_view url) override { return openInBrowser(url); }
	bool reveal(const std::filesystem::path& path) override { return revealInFileBrowser(path); }

private:
	HostInstance& host_;
};

static bool launch(const std::string& target, bool isPath)
{
	if (target.empty()) {
		return false;
	}
#if defined(_WIN32)
	(void)isPath;  // ShellExecute opens a folder and a URL the same way.
	const std::wstring wide = pathFromText(target).wstring();
	return reinterpret_cast<std::intptr_t>(ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
#else
	// posix_spawn, never a shell: the target is passed as one argument, so no quoting applies.
#if defined(__APPLE__)
	const char* program = "/usr/bin/open";
	std::vector<std::string> args{program};
	if (isPath) {
		args.emplace_back("-R");
	}
#else
	const char* program = "xdg-open";
	std::vector<std::string> args{program};
	(void)isPath;
#endif
	args.push_back(target);
	std::vector<char*> argv;
	for (std::string& a : args) {
		argv.push_back(a.data());
	}
	argv.push_back(nullptr);
	pid_t pid = 0;
	const int result = posix_spawnp(&pid, program, nullptr, nullptr, argv.data(), environ);
	if (result != 0) {
		return false;
	}
	int status = 0;
	waitpid(pid, &status, 0);
	return WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}

bool openInBrowser(std::string_view url)
{
	return launch(std::string(url), false);
}

bool revealInFileBrowser(const std::filesystem::path& path)
{
#if defined(_WIN32)
	if (path.empty()) {
		return false;
	}
	std::error_code ec;
	if (std::filesystem::is_directory(path, ec)) {
		return reinterpret_cast<std::intptr_t>(ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
	}
	// Opening a file would start its program, so the folder opens with the file selected.
	const PIDLIST_ABSOLUTE item = ILCreateFromPathW(std::filesystem::path(path).make_preferred().c_str());
	if (item == nullptr) {
		return false;
	}
	const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
	const HRESULT shown = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
	if (SUCCEEDED(com)) {
		CoUninitialize();
	}
	ILFree(item);
	return SUCCEEDED(shown);
#elif defined(__APPLE__)
	return launch(path.string(), true);
#else
	// `xdg-open` starts a file's program, so a file's folder opens.
	std::error_code ec;
	return launch((std::filesystem::is_regular_file(path, ec) ? path.parent_path() : path).string(), true);
#endif
}

thread_local Phase HostInstance::threadPhase_ = Phase::None;

void HostInstance::setChangeTime(Time time) noexcept
{
	// A value set by a script comes at -2000000000.
	constexpr Time kNoTime = -1e9;
	if (std::isfinite(time) && time > kNoTime) {
		changeTime_.store(time);
	}
}

namespace {

// Trivially destructible, so no destructor runs in the host's threads when the plug-in unloads.
struct PendingWrite {
	const HostInstance* host;
	ParameterId id;
};
constexpr int kMaxPendingWrites = 8;
thread_local PendingWrite t_pendingWrites[kMaxPendingWrites];
thread_local int t_pendingWriteCount = 0;

}  // namespace

HostInstance::WriteScope::WriteScope(const HostInstance& host, ParameterId id) noexcept
{
	if (t_pendingWriteCount < kMaxPendingWrites) {
		t_pendingWrites[t_pendingWriteCount++] = PendingWrite{&host, id};
		marked_ = true;
	}
}

HostInstance::WriteScope::~WriteScope()
{
	if (marked_) {
		--t_pendingWriteCount;
	}
}

bool HostInstance::isWriting(ParameterId id) const noexcept
{
	for (int i = 0; i < t_pendingWriteCount; ++i) {
		if (t_pendingWrites[i].host == this && t_pendingWrites[i].id == id) {
			return true;
		}
	}
	return false;
}

bool HostInstance::isWriting() const noexcept
{
	for (int i = 0; i < t_pendingWriteCount; ++i) {
		if (t_pendingWrites[i].host == this) {
			return true;
		}
	}
	return false;
}

// ---- OfxHostServices ----------------------------------------------------------------------------

HostInstance::HostInstance(const Suites& suites, const HostProfile& profile, std::string pluginId, LogService& log, OfxImageEffectHandle handle)
: suites_(suites), profile_(profile), pluginId_(std::move(pluginId)), log_(log), handle_(handle), threading_(suites_, profile_), state_(std::make_unique<InstanceState>(*this)),
  feedback_(std::make_unique<HostFeedback>(*this)), time_(std::make_unique<HostTime>(*this)), paths_(std::make_unique<HostPaths>(*this))
{
}

HostInstance::~HostInstance() = default;

void HostInstance::forgetLastMessage()
{
	LastMessage& last = lastMessage();
	const std::lock_guard<std::mutex> lock(last.mutex);
	last.text.clear();
}

PersistenceService& HostInstance::state() noexcept
{
	return *state_;
}

Error HostInstance::bindParameterSet()
{
	if (suites_.imageEffect->getParamSet(handle_, &paramSet_) != kOfxStatOK || paramSet_ == nullptr) {
		return Error::make(ErrorCode::BadHandle, "The instance has no parameter set");
	}
	return Error::none();
}

OfxParamHandle HostInstance::findParameter(const std::string& name, PropertySet* properties) const
{
	OfxParamHandle handle = nullptr;
	OfxPropertySetHandle props = nullptr;
	if (paramSet_ == nullptr || suites_.parameter->paramGetHandle(paramSet_, name.c_str(), &handle, &props) != kOfxStatOK) {
		return nullptr;
	}
	if (properties != nullptr) {
		*properties = PropertySet(suites_.property, props);
	}
	return handle;
}

void HostInstance::bindContextParameter(EffectKind context)
{
	contextParameter_ = nullptr;
	if (const char* required = requiredParameterName(context)) {
		contextParameter_ = findParameter(required);
		if (contextParameter_ == nullptr) {
			log_.warning("The host has no " + std::string(required) + " parameter in this context");
		}
	}
}

void HostInstance::bindClips(const std::vector<std::string>& inputs)
{
	clips_.clear();
	std::vector<std::string> names = inputs;
	names.emplace_back(kOfxImageEffectOutputClipName);
	for (const std::string& name : names) {
		OfxImageClipHandle handle = nullptr;
		OfxPropertySetHandle props = nullptr;
		if (suites_.imageEffect->clipGetHandle(handle_, name.c_str(), &handle, &props) == kOfxStatOK && handle != nullptr) {
			clips_[name] = handle;
		}
	}
}

void HostInstance::bindState()
{
	state_->loadFrom(findParameter(kInstanceStateParameterKey));
	restored_ = !state_->keys().empty();
	Bytes reference;
	if (state_->load(ProjectScale::kStateKey, reference).ok()) {
		projectScale_.restore(reference);
	}
}

bool HostInstance::canWrite() const noexcept
{
	switch (threadPhase_) {
	case Phase::Render:
	case Phase::Geometry:
	case Phase::ClipPreferences:
	case Phase::Destroy:
		// An edit another thread has open does not cover this one.
		return false;
	default:
		return phaseAllowsParameterWrites(threadPhase_) || editDepth_.load() > 0;
	}
}

Error HostInstance::beginEdit(std::string_view name)
{
	if (editDepth_++ == 0) {
		editSerial_++;
	}
	if (!canWrite()) {
		editDepth_--;
		return Error::make(ErrorCode::WrongPhase, "Parameter writes are not allowed in this phase").with("phase", std::string(toString(threadPhase_)));
	}
	if (suites_.parameter->paramEditBegin != nullptr && paramSet_ != nullptr) {
		const std::string n(name);
		Error e = statusToError(suites_.parameter->paramEditBegin(paramSet_, n.c_str()), "paramEditBegin");
		if (e) {
			editDepth_--;
		}
		return e;
	}
	return Error::none();
}

Error HostInstance::endEdit()
{
	if (editDepth_.load() > 0) {
		editDepth_--;
	}
	if (suites_.parameter->paramEditEnd != nullptr && paramSet_ != nullptr) {
		return statusToError(suites_.parameter->paramEditEnd(paramSet_), "paramEditEnd");
	}
	return Error::none();
}

void HostInstance::logOnce(const std::string& message)
{
	{
		std::lock_guard<std::mutex> lock(noticeMutex_);
		if (!notices_.insert(message).second) {
			return;
		}
	}
	log_.info(message);
}

RenderInfo HostInstance::renderInfo(const RenderMoment& moment, EffectKind context, const std::vector<std::string>& inputs)
{
	RenderInfo info;
	info.time = moment.time;
	info.frameRate = time().frameRate();
	info.renderScale = moment.renderScale;
	info.field = moment.field;
	info.draft = moment.draft;
	info.interactive = moment.interactive;
	info.sequential = moment.sequential;
	info.view = moment.view;
	info.renderWindow = moment.window;
	info.projectSize = time().projectSize();
	info.projectOffset = time().projectOffset();
	info.pixelAspect = time().projectPixelAspect();
	info.resolvePage = resolvePage_;
	info.effectDuration = time().effectDuration();
	for (const std::string& clip : inputs) {
		info.clips.push_back(time().clipTiming(clip));
	}
	info.clips.push_back(time().clipTiming(kOfxImageEffectOutputClipName));
	if (context == EffectKind::Transition) {
		info.transition = contextParameter(moment.time);
	} else if (context == EffectKind::Retimer) {
		info.sourceTime = contextParameter(moment.time);
	}
	return info;
}

std::string HostInstance::colourspace(const std::vector<std::string>& inputs) const
{
	static constexpr std::string_view kReference = "OfxColourspace_";
	const auto named = [this](const std::string& clip) {
		if (clipHandle(clip) == nullptr) {
			return std::string();
		}
		return clipProperties(clip).getString(kOfxImageClipPropColourspace, std::string(), 0);
	};
	std::string name = named(kOfxImageEffectOutputClipName);
	if (name.rfind(kReference, 0) == 0) {
		name = named(name.substr(kReference.size()));
	}
	if (!name.empty()) {
		return name;
	}
	for (const std::string& clip : inputs) {
		name = named(clip);
		if (!name.empty() && name.rfind(kReference, 0) != 0) {
			return name;
		}
	}
	return std::string();
}

PropertySet HostInstance::properties() const
{
	OfxPropertySetHandle handle = nullptr;
	if (suites_.imageEffect->getPropertySet(handle_, &handle) != kOfxStatOK) {
		return {};
	}
	return PropertySet(suites_.property, handle);
}

PropertySet HostInstance::paramSetProperties() const
{
	OfxPropertySetHandle handle = nullptr;
	if (paramSet_ == nullptr || suites_.parameter->paramSetGetPropertySet == nullptr || suites_.parameter->paramSetGetPropertySet(paramSet_, &handle) != kOfxStatOK) {
		return {};
	}
	return PropertySet(suites_.property, handle);
}

bool HostInstance::losesStateWrites() const noexcept
{
	return resolvePage_ == resolve::kPageColor && profile_.has(Quirk::ColorPageLosesStateWrites);
}

void HostInstance::requestPendingSync(Action action)
{
	if (action == Action::Render && !rendered_.exchange(true) && syncAtRender_.exchange(false)) {
		requestSync();
	}
	if (!losesStateWrites()) {
		return;
	}
	const bool reverted = state_->wasReverted();
	if (repeatSync_.exchange(false) || reverted) {
		requestSync();
	}
}

void HostInstance::requestSync()
{
	// The end of instance creation commits what creation stores.
	if (threadPhase_ == Phase::CreateInstance) {
		return;
	}
	if (!rendered_ && profile_.has(Quirk::SyncRequestBeforeRenderAborts)) {
		syncAtRender_ = true;
		// A render that started meanwhile did not see the request.
		if (!rendered_ || !syncAtRender_.exchange(false)) {
			return;
		}
	}
	if (const PropertySet set = paramSetProperties(); set.valid()) {
		set.trySetInt(kOfxPropParamSetNeedsSyncing, 1);
	}
}

Point2D HostInstance::projectSize() const
{
	const std::vector<double> v = properties().getDoubles(kOfxImageEffectPropProjectSize);
	return v.size() == 2 ? Point2D{v[0], v[1]} : Point2D{};
}

Point2D HostInstance::projectOffset() const
{
	const std::vector<double> v = properties().getDoubles(kOfxImageEffectPropProjectOffset);
	return v.size() == 2 ? Point2D{v[0], v[1]} : Point2D{};
}

bool HostInstance::resetProjectReference()
{
	if (!profile_.has(Quirk::ReducedPlaybackShrinksProject)) {
		return false;
	}
	projectScale_.reset();
	state().remove(ProjectScale::kStateKey);
	return true;
}

double HostInstance::canonicalScale()
{
	if (!profile_.has(Quirk::ReducedPlaybackShrinksProject) || resolvePage_ == resolve::kPageFusion) {
		return 1.0;
	}
	const Point2D size = projectSize();
	std::optional<Bytes> changed;
	const double factor = projectScale_.factor(size, statedTimelineSize(paths()), changed);
	if (changed) {
		state().store(ProjectScale::kStateKey, *changed);
	}
	return factor;
}

std::optional<double> HostInstance::contextParameter(Time time) const
{
	double value = 0;
	if (contextParameter_ == nullptr || suites_.parameter->paramGetValueAtTime(contextParameter_, time, &value) != kOfxStatOK) {
		return std::nullopt;
	}
	return value;
}

OfxImageClipHandle HostInstance::clipHandle(std::string_view name) const noexcept
{
	auto it = clips_.find(std::string(name));
	return it == clips_.end() ? nullptr : it->second;
}

PropertySet HostInstance::clipProperties(std::string_view name) const
{
	OfxImageClipHandle handle = clipHandle(name);
	if (handle == nullptr) {
		return {};
	}
	OfxPropertySetHandle props = nullptr;
	if (suites_.imageEffect->clipGetPropertySet(handle, &props) != kOfxStatOK) {
		return {};
	}
	return PropertySet(suites_.property, props);
}

OFXGRIP_NAMESPACE_END
