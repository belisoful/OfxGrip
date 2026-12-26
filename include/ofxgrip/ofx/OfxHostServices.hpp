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
#include <ofxgrip/core/LicensingSeam.hpp>
#include <ofxgrip/core/Manifest.hpp>
#include <ofxgrip/ofx/PropertySet.hpp>
#include <ofxgrip/ofx/Suites.hpp>
#include <ofxgrip/ofx/effect/FileLogger.hpp>
#include <ofxgrip/ofx/effect/HostInstance.hpp>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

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
	Phase phase() const override { return HostInstance::threadPhase(); }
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
	void setPhase(Phase phase) noexcept { HostInstance::setThreadPhase(phase); }
	/*! The host's side of the instance, which the adapter shares with a native effect.
	    Introduced in OfxGrip 0.5.0. */
	HostInstance& host() noexcept { return host_; }
	const HostInstance& host() const noexcept { return host_; }
	/*! Restores the calling thread's previous phase on scope exit. */
	class PhaseScope : public HostInstance::PhaseScope {
	public:
		PhaseScope(OfxHostServices& services, Phase phase) : HostInstance::PhaseScope(phase) { (void)services; }
	};

	/*! Marks a parameter as being written by the calling thread until the scope ends. A host
	    that reports the plug-in's own write back inside `paramSetValue` (Q-RESOLVE-039) is
	    recognized through it. Introduced in OfxGrip 0.5.0. */
	class WriteScope : public HostInstance::WriteScope {
	public:
		WriteScope(const OfxHostServices& services, ParameterId id) noexcept : HostInstance::WriteScope(services.host(), id) {}
	};
	/*! Whether the calling thread is inside a host call that writes this instance's parameter.
	    Introduced in OfxGrip 0.5.0. */
	bool isWriting(ParameterId id) const noexcept { return host_.isWriting(id); }
	/*! Whether the calling thread is inside a host call that writes any parameter of this
	    instance. Introduced in OfxGrip 0.5.0. */
	bool isWriting() const noexcept { return host_.isWriting(); }

	const Suites& suites() const noexcept { return host_.suites(); }
	EventBus& bus() noexcept { return bus_; }
	const EffectManifest& manifest() const noexcept { return manifest_; }
	OfxImageEffectHandle instanceHandle() const noexcept { return host_.handle(); }
	PropertySet instanceProperties() const { return host_.properties(); }
	OfxParamSetHandle paramSet() const noexcept { return host_.paramSet(); }
	/*! The property set of the instance's parameter set, invalid when the host has none.
	    Introduced in OfxGrip 0.5.0. */
	PropertySet paramSetProperties() const { return host_.paramSetProperties(); }
	/*! `HostInstance::requestSync`. Introduced in OfxGrip 0.5.0. */
	void requestSync() { host_.requestSync(); }
	/*! The context the host created the instance for, or the effect's kind when the host does
	    not say. Known after `bind`. Introduced in OfxGrip 0.5.0. */
	EffectKind context() const noexcept { return context_; }
	/*! The input clips of the instance's context: `EffectManifest::clipsFor(context())`. Known
	    after `bind`. Introduced in OfxGrip 0.5.0. */
	const std::vector<ClipSpec>& inputClips() const noexcept { return inputClips_; }
	/*! The value of the parameter OpenFX requires in the instance's context, which the host
	    controls: `Transition` in a transition and `SourceTime` in a retimer. Empty in any other
	    context, or when the host has no such parameter. Introduced in OfxGrip 0.5.0. */
	std::optional<double> contextParameter(Time time) const { return host_.contextParameter(time); }
	/*! Whether a handle is the parameter `contextParameter` reads. An effect that declares it
	    cannot write it. Introduced in OfxGrip 0.5.0. */
	bool isContextParameter(OfxParamHandle handle) const noexcept { return host_.isContextParameter(handle); }
	OfxImageClipHandle clipHandle(std::string_view name) const noexcept { return host_.clipHandle(name); }
	PropertySet clipProperties(std::string_view name) const { return host_.clipProperties(name); }
	const ParameterBinding* binding(ParameterId id) const noexcept;
	const std::map<ParameterId, ParameterBinding>& bindings() const noexcept { return bindings_; }
	/*! The bound parameter IDs in declaration order. */
	const std::vector<ParameterId>& orderedIds() const noexcept { return orderedIds_; }
	/*! The Resolve page the instance was created on, or empty. */
	const std::string& resolvePage() const noexcept { return host_.resolvePage(); }
	void setResolvePage(std::string page) { host_.setResolvePage(std::move(page)); }
	/*! Whether the factory allows debug features; decides whether the debug menu binds. Set
	    before `bind`. */
	void setDebugFeaturesAllowed(bool allowed) noexcept { debugAllowed_ = allowed; }
	bool debugFeaturesAllowed() const noexcept { return debugAllowed_; }
	/*! The licensing provider the plug-in's instances share, or null to create one from the
	    manifest. Set before `attach`. Introduced in OfxGrip 0.4.0. */
	void setLicensingProvider(std::shared_ptr<LicensingProvider> provider) { licensingProvider_ = std::move(provider); }
	const std::shared_ptr<LicensingProvider>& licensingProvider() const noexcept { return licensingProvider_; }
	/*! What saves the instance when an `EditScope` closes. Without it the scope posts `Flush` and
	    commits the state. Set at `attach`. Introduced in OfxGrip 0.5.0. */
	void setFlush(std::function<void()> flush) { flush_ = std::move(flush); }
	/*! `HostInstance::canonicalScale`. Introduced in OfxGrip 0.5.0. */
	double canonicalScale() { return host_.canonicalScale(); }
	/*! Forgets the reference of `canonicalScale`, in memory and in the state. Returns false on a
	    host without Q-RESOLVE-041. Introduced in OfxGrip 0.5.0. */
	bool resetProjectReference() { return host_.resetProjectReference(); }
	/*! The project size and offset the host states, before `canonicalScale`. */
	Point2D hostProjectSize() const { return host_.projectSize(); }
	Point2D hostProjectOffset() const { return host_.projectOffset(); }

	/*! Logs `message` at the info level the first time the instance sees it. Introduced in
	    OfxGrip 0.5.0. */
	void logOnce(const std::string& message) { host_.logOnce(message); }
	/*! Records a render on an API. True for the instance's first render on that API. Safe on
	    concurrent render threads. Introduced in OfxGrip 0.5.0. */
	bool firstRenderOn(GpuApi api) noexcept { return host_.firstRenderOn(api); }

private:
	struct Impl;
	const HostProfile& profile_;
	const EffectManifest& manifest_;
	Identity identity_;
	EventBus& bus_;
	LogService& logger_;
	HostInstance host_;
	std::map<ParameterId, ParameterBinding> bindings_;
	std::vector<ParameterId> orderedIds_;
	std::map<std::string, ParameterId> idsByKey_;
	EffectKind context_{EffectKind::Filter};
	std::vector<ClipSpec> inputClips_;
	bool debugAllowed_{true};
	std::shared_ptr<LicensingProvider> licensingProvider_;
	std::function<void()> flush_;
	std::unique_ptr<Impl> impl_;
};

OFXGRIP_NAMESPACE_END
