// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  OfxHostServices.hpp
	@brief The `HostServices` implementation over the OpenFX suites, plus the file logger and the
	       per-OS directories the adapter uses before an instance exists.

	Introduced in OfxGrip 0.1.0. One `OfxHostServices` exists per effect instance. It binds the
	manifest's parameters to their OpenFX handles by key, reads and writes values by type, keeps
	the persistence blobs in the hidden state parameter, validates the message suites, and runs
	parallel work through the host's thread suite or its own pool, as the profile decides.
*/
#pragma once

#include <ofxgrip/core/Events.hpp>
#include <ofxgrip/core/HostProfile.hpp>
#include <ofxgrip/core/HostServices.hpp>
#include <ofxgrip/core/Licensing.hpp>
#include <ofxgrip/core/Manifest.hpp>
#include <ofxgrip/ofx/PropertySet.hpp>
#include <ofxgrip/ofx/Suites.hpp>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! A log that writes to a file under the per-OS log directory and to stderr. Thread-safe. */
class FileLogger final : public LogService {
public:
	explicit FileLogger(std::string name);
	~FileLogger() override;
	void log(LogLevel level, std::string_view message) override;
	void setLevel(LogLevel level) noexcept { level_ = level; }
	LogLevel level() const noexcept { return level_; }
	const std::filesystem::path& path() const noexcept { return path_; }
	/*! Mirrors every line to stderr as well as the file. Off by default. */
	void setEcho(bool on) noexcept { echo_ = on; }

private:
	std::mutex mutex_;
	std::string name_;
	std::filesystem::path path_;
	LogLevel level_{LogLevel::Info};
	bool echo_{false};
	void* file_{nullptr};
};

/*! The per-OS log directory: `~/Library/Logs/OfxGrip` on macOS, `%LOCALAPPDATA%\OfxGrip\Logs`
    on Windows, `$XDG_STATE_HOME/ofxgrip/log` or `~/.local/state/ofxgrip/log` on Linux. The
    `OFXGRIP_LOG_DIR` environment variable, read once at load, overrides it for tests and tools. */
std::filesystem::path defaultLogDirectory();
/*! The per-OS cache directory for a plug-in identifier (`~/Library/Caches/OfxGrip/<id>` on
    macOS). `OFXGRIP_CACHE_DIR` overrides the root for tests and tools. */
std::filesystem::path defaultCacheDirectory(std::string_view pluginId);
/*! The per-OS user support directory for a plug-in identifier, where user presets live
    (`~/Library/Application Support/OfxGrip/<id>` on macOS). `OFXGRIP_SUPPORT_DIR` overrides
    the root. */
std::filesystem::path defaultUserSupportDirectory(std::string_view pluginId);
/*! The instance channel's folder, which every OfxGrip plug-in of the user shares:
    `~/Library/Application Support/OfxGrip/Channel` on macOS, `%LOCALAPPDATA%\OfxGrip\Channel`
    on Windows (machine state, kept out of the roaming profile), and `Channel` beside the
    support folders on Linux. `OFXGRIP_SUPPORT_DIR` overrides the root. Introduced in
    OfxGrip 0.5.0. */
std::filesystem::path defaultChannelDirectory();

/*! One bound parameter. */
struct ParameterBinding {
	ParameterSpec spec;
	OfxParamHandle handle{nullptr};
	PropertySet properties;
	/*! The hidden string that keeps a font menu's family name (`fontFamilyParameterName`), or
	    null. Introduced in OfxGrip 0.5.0. */
	OfxParamHandle familyHandle{nullptr};
};

/*! The services. */
class OfxHostServices final : public HostServices {
public:
	OfxHostServices(const Suites& suites,
	                const HostProfile& profile,
	                const EffectManifest& manifest,
	                Identity identity,
	                EventBus& bus,
	                LogService& logger,
	                OfxImageEffectHandle instance);
	~OfxHostServices() override;

	const Identity& identity() const override { return identity_; }
	const HostProfile& profile() const override { return profile_; }
	/*! The phase of the calling thread. A host may call a main-thread action while render threads
	    are inside render actions, so the phase is tracked per thread. */
	Phase phase() const override { return threadPhase_; }
	ParameterService& parameters() override;
	PersistenceService& persistence() override;
	FeedbackService& feedback() override;
	ThreadingService& threading() override;
	LogService& log() override { return logger_; }
	TimeService& time() override;
	PathService& paths() override;

	/*! Fetches the parameter and clip handles. Called once after the instance exists. */
	Error bind();
	/*! Copies a font menu's current family into its hidden family string. The adapter calls it
	    when the host reports a change to the menu. Introduced in OfxGrip 0.5.0. */
	void recordFontFamily(ParameterId id);
	/*! Points each font menu back at the family its hidden string names.
	    @discussion Called at instance creation. A menu whose stored family is in this machine's
	    list selects it. A menu with no stored family records its current one. A family missing
	    from the list leaves the menu and the stored name as they are, so the instance finds the
	    family again where it is installed. Introduced in OfxGrip 0.5.0. */
	void repairFontMenus();
	void setPhase(Phase phase) noexcept { threadPhase_ = phase; }
	/*! Restores the calling thread's previous phase on scope exit. */
	class PhaseScope {
	public:
		PhaseScope(OfxHostServices& services, Phase phase) : previous_(services.phase()) { services.setPhase(phase); }
		~PhaseScope() { threadPhase_ = previous_; }

	private:
		Phase previous_;
	};

	/*! Marks a parameter as being written by the calling thread until the scope ends. A host
	    that reports the plug-in's own write back inside `paramSetValue` (Q-RESOLVE-039) is
	    recognized through it. Introduced in OfxGrip 0.5.0. */
	class WriteScope {
	public:
		WriteScope(const OfxHostServices& services, ParameterId id) noexcept;
		~WriteScope();
		WriteScope(const WriteScope&) = delete;
		WriteScope& operator=(const WriteScope&) = delete;

	private:
		bool marked_{false};
	};
	/*! Whether the calling thread is inside a host call that writes this instance's parameter.
	    Introduced in OfxGrip 0.5.0. */
	bool isWriting(ParameterId id) const noexcept;
	/*! Whether the calling thread is inside a host call that writes any parameter of this
	    instance. Introduced in OfxGrip 0.5.0. */
	bool isWriting() const noexcept;

	const Suites& suites() const noexcept { return suites_; }
	EventBus& bus() noexcept { return bus_; }
	const EffectManifest& manifest() const noexcept { return manifest_; }
	OfxImageEffectHandle instanceHandle() const noexcept { return instance_; }
	PropertySet instanceProperties() const;
	OfxParamSetHandle paramSet() const noexcept { return paramSet_; }
	/*! The property set of the instance's parameter set, invalid when the host has none.
	    Introduced in OfxGrip 0.5.0. */
	PropertySet paramSetProperties() const;
	/*! Sets `OfxPropParamSetNeedsSyncing`, so the host sends `SyncPrivateData` before it next
	    saves or copies the instance.
	    @discussion The persistence service calls it each time the state changes outside instance
	    creation. A render or region action cannot write parameters, so state first stored there
	    waits for the sync. The host sets the property back to 0 after the sync. The adapter
	    never does, because a host that lacks the property syncs before every save. Introduced in
	    OfxGrip 0.5.0. */
	void requestSync();
	/*! The context the host created the instance for, or the effect's kind when the host does
	    not say. Known after `bind`. Introduced in OfxGrip 0.5.0. */
	EffectKind context() const noexcept { return context_; }
	/*! The input clips of the instance's context: `EffectManifest::clipsFor(context())`. Known
	    after `bind`. Introduced in OfxGrip 0.5.0. */
	const std::vector<ClipSpec>& inputClips() const noexcept { return inputClips_; }
	/*! The value of the parameter OpenFX requires in the instance's context, which the host
	    controls: `Transition` in a transition and `SourceTime` in a retimer. Empty in any other
	    context, or when the host has no such parameter. Introduced in OfxGrip 0.5.0. */
	std::optional<double> contextParameter(Time time) const;
	/*! Whether a handle is the parameter `contextParameter` reads. An effect that declares it
	    cannot write it. Introduced in OfxGrip 0.5.0. */
	bool isContextParameter(OfxParamHandle handle) const noexcept { return handle != nullptr && handle == contextParameter_; }
	OfxImageClipHandle clipHandle(std::string_view name) const noexcept;
	PropertySet clipProperties(std::string_view name) const;
	const ParameterBinding* binding(ParameterId id) const noexcept;
	const std::map<ParameterId, ParameterBinding>& bindings() const noexcept { return bindings_; }
	/*! The bound parameter IDs in declaration order. */
	const std::vector<ParameterId>& orderedIds() const noexcept { return orderedIds_; }
	/*! The Resolve page the instance was created on, or empty. */
	const std::string& resolvePage() const noexcept { return resolvePage_; }
	void setResolvePage(std::string page) { resolvePage_ = std::move(page); }
	/*! Whether the factory allows debug features; decides whether the debug menu binds. Set
	    before `bind`. */
	void setDebugFeaturesAllowed(bool allowed) noexcept { debugAllowed_ = allowed; }
	bool debugFeaturesAllowed() const noexcept { return debugAllowed_; }
	/*! The licensing provider the plug-in's instances share, or null to create one from the
	    manifest. Set before `attach`. Introduced in OfxGrip 0.4.0. */
	void setLicensingProvider(std::shared_ptr<LicensingProvider> provider) { licensingProvider_ = std::move(provider); }
	const std::shared_ptr<LicensingProvider>& licensingProvider() const noexcept { return licensingProvider_; }
	/*! The factor from the host's canonical coordinates to the effect's, 1 or more.
	    @discussion Q-RESOLVE-041: on Resolve's Edit and Color pages a reduced playback
	    resolution shrinks the project and keeps the render scale at 1. The instance keeps the
	    largest project size of the current shape it has seen, in its state, as the reference.
	    A timeline size a companion states in the channel (`ChannelTimelineSize`) replaces the
	    reference when it has the current shape and is no smaller than the stated project, so a
	    statement corrects an instance created at a reduced resolution and a timeline made
	    smaller.
	    The factor is the reference width over the current width. The adapter multiplies the
	    host's canonical values by it and divides the render scale by it, so the effect sees the
	    reference project at a reduced render scale. Each call reads the project size and
	    updates the reference. Introduced in OfxGrip 0.5.0. */
	double canonicalScale();
	/*! Forgets the reference of `canonicalScale`, in memory and in the state. Returns false on a
	    host without Q-RESOLVE-041. Introduced in OfxGrip 0.5.0. */
	bool resetProjectReference();
	/*! The project size and offset the host states, before `canonicalScale`. */
	Point2D hostProjectSize() const;
	Point2D hostProjectOffset() const;

	/*! Logs `message` at the info level the first time the instance sees it. Introduced in
	    OfxGrip 0.5.0. */
	void logOnce(const std::string& message)
	{
		{
			std::lock_guard<std::mutex> lock(noticeMutex_);
			if (!notices_.insert(message).second) {
				return;
			}
		}
		log().info(message);
	}
	/*! Records a render on an API. True for the instance's first render on that API. Safe on
	    concurrent render threads. Introduced in OfxGrip 0.5.0. */
	bool firstRenderOn(GpuApi api) noexcept
	{
		const std::uint32_t bit = 1u << static_cast<unsigned>(api);
		return (renderApis_.fetch_or(bit) & bit) == 0;
	}

private:
	struct Impl;
	Suites suites_;
	const HostProfile& profile_;
	const EffectManifest& manifest_;
	Identity identity_;
	EventBus& bus_;
	LogService& logger_;
	OfxImageEffectHandle instance_;
	OfxParamSetHandle paramSet_{nullptr};
	static thread_local Phase threadPhase_;
	std::map<ParameterId, ParameterBinding> bindings_;
	std::vector<ParameterId> orderedIds_;
	std::map<std::string, ParameterId> idsByKey_;
	std::map<std::string, OfxImageClipHandle> clips_;
	EffectKind context_{EffectKind::Filter};
	std::vector<ClipSpec> inputClips_;
	OfxParamHandle contextParameter_{nullptr};
	std::string resolvePage_;
	bool debugAllowed_{true};
	std::shared_ptr<LicensingProvider> licensingProvider_;
	std::atomic<std::uint32_t> renderApis_{0};
	std::mutex noticeMutex_;
	std::set<std::string> notices_;
	mutable std::mutex referenceMutex_;
	Point2D referenceSize_{};
	std::unique_ptr<Impl> impl_;
};

OFXGRIP_NAMESPACE_END
