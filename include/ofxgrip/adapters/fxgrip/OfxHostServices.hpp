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

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/adapters/fxgrip/Events.hpp>
#include <ofxgrip/ofx/host/HostProfile.hpp>
#include <ofxgrip/adapters/fxgrip/HostServices.hpp>
#include <ofxgrip/core/LicensingSeam.hpp>
#include <ofxgrip/adapters/fxgrip/Manifest.hpp>
#include <ofxgrip/ofx/api/PropertySet.hpp>
#include <ofxgrip/ofx/api/Suites.hpp>
#include <ofxgrip/ofx/effect/FileLogger.hpp>
#include <ofxgrip/ofx/effect/HostInstance.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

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

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! One bound parameter. */
struct ParameterBinding {
	ParameterSpec spec;
	OfxParamHandle handle{nullptr};
	PropertySet properties;
};

/*! The services. */
class OfxHostServices final : public HostServices {
public:
	/*! The services of an instance. `parameters` are the records of the manifest and of the
	    framework; one the host lacks is left out. The instance, the manifest, and the bus outlive
	    the services. */
	OfxHostServices(ImageEffect& instance, const EffectManifest& manifest, Identity identity, EventBus& bus, const std::vector<ParameterSpec>& parameters);
	~OfxHostServices() override;

	const Identity& identity() const override { return identity_; }
	const HostProfile& profile() const override { return host_.profile(); }
	/*! The phase of the calling thread. A host may call a main-thread action while render threads
	    are inside render actions, so the phase is tracked per thread. */
	Phase phase() const override { return HostInstance::threadPhase(); }
	ParameterService& parameters() override;
	PersistenceService& persistence() override;
	FeedbackService& feedback() override;
	ThreadingService& threading() override;
	LogService& log() override { return host_.log(); }
	TimeService& time() override;
	PathService& paths() override;

	/*! Copies a font menu's current family into its hidden family string. The adapter calls it
	    when the host reports a change to a parameter. Introduced in OfxGrip 0.5.0. */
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
	    not say. Introduced in OfxGrip 0.5.0. */
	EffectKind context() const { return effect_.context(); }
	/*! The input clips of the instance's context: `EffectManifest::clipsFor(context())`.
	    Introduced in OfxGrip 0.5.0. */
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
	/*! The licensing provider the plug-in's instances share, or null to create one from the
	    manifest. Set before `attach`. Introduced in OfxGrip 0.4.0. */
	void setLicensingProvider(std::shared_ptr<LicensingProvider> provider) { licensingProvider_ = std::move(provider); }
	const std::shared_ptr<LicensingProvider>& licensingProvider() const noexcept { return licensingProvider_; }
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
	class Params;
	class Traffic;
	ImageEffect& effect_;
	HostInstance& host_;
	const EffectManifest& manifest_;
	Identity identity_;
	EventBus& bus_;
	std::map<ParameterId, ParameterBinding> bindings_;
	std::vector<ParameterId> orderedIds_;
	std::map<std::string, ParameterId> idsByKey_;
	std::vector<ClipSpec> inputClips_;
	std::shared_ptr<LicensingProvider> licensingProvider_;
	std::unique_ptr<Params> params_;
	std::unique_ptr<Traffic> traffic_;
};

OFXGRIP_FXGRIP_NAMESPACE_END
