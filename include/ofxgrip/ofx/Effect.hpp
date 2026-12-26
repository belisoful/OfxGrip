// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Effect.hpp
	@brief The effect base a plug-in subclasses, the render context it renders into, and the
	       factory that creates instances.

	Introduced in OfxGrip 0.1.0. `Effect` is OfxGrip's `FxGripTileableEffect`: it owns the
	extension system, the event bus, and the host services, answers every OpenFX action through
	the dispatcher, and exposes override points for the author. Render receives a `RenderContext`
	holding the immutable snapshot, the action arguments, the output image, and the input images,
	and nothing else (D-002, D-003).
*/
#pragma once

#include <ofxgrip/core/Events.hpp>
#include <ofxgrip/core/Extension.hpp>
#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/Manifest.hpp>
#include <ofxgrip/core/About.hpp>
#include <ofxgrip/core/AnalysisExtension.hpp>
#include <ofxgrip/core/PhysicsBakeExtension.hpp>
#include <ofxgrip/core/SceneExtension.hpp>
#include <ofxgrip/core/ChannelRelay.hpp>
#include <ofxgrip/core/Debug.hpp>
#include <ofxgrip/core/I18n.hpp>
#include <ofxgrip/core/InstanceTracker.hpp>
#include <ofxgrip/core/Licensing.hpp>
#include <ofxgrip/core/Regression.hpp>
#include <ofxgrip/core/MetaExtension.hpp>
#include <ofxgrip/core/Overlay.hpp>
#include <ofxgrip/core/Parameters.hpp>
#include <ofxgrip/core/Presets.hpp>
#include <ofxgrip/core/RenderSnapshot.hpp>
#include <ofxgrip/core/Telemetry.hpp>
#include <ofxgrip/core/VersioningExtension.hpp>
#include <ofxgrip/core/VisibilityExtension.hpp>
#include <ofxgrip/ofx/Actions.hpp>
#include <ofxgrip/ofx/Analysis.hpp>
#include <ofxgrip/ofx/OfxHostServices.hpp>
#include <ofxgrip/ofx/effect/ClipPreferences.hpp>
#include <ofxgrip/ofx/effect/InputImage.hpp>
#include <ofxgrip/ofx/effect/RenderFrame.hpp>

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! What a manifest-based effect's render reads and writes: the frame, and the host's services. */
class RenderContext : public RenderFrame {
public:
	RenderContext(const RenderSnapshot& snapshotRef, const RenderArgs& argsRef, HostServices& servicesRef)
	: RenderFrame(snapshotRef, argsRef, servicesRef.threading(), servicesRef.feedback()), services(servicesRef)
	{
	}
	/*! Another view of a frame's images. The frame outlives it. Introduced in OfxGrip 0.5.0. */
	RenderContext(const RenderFrame& frame, HostServices& servicesRef) : RenderFrame(frame, servicesRef.threading(), servicesRef.feedback()), services(servicesRef) {}

	HostServices& services;
};

/*! `ClipPreferences`, after the effect's hook. An observer may edit `preferences` and set
    `handled`. Introduced in OfxGrip 0.5.0. */
struct ClipPreferencesEvent : Event {
	explicit ClipPreferencesEvent(ClipPreferences& answers) : Event(EventId::ClipPreferences), preferences(answers) {}
	ClipPreferences& preferences;
	bool handled{false};
};

class ImageEffect;
struct ManifestFeature;

/*! The effect base. */
class Effect : public EffectHost {
public:
	Effect();
	~Effect() override;
	Effect(const Effect&) = delete;
	Effect& operator=(const Effect&) = delete;

	HostServices& services() override;
	EventBus& bus() override { return *bus_; }
	const EffectManifest& manifest() const override;
	Effect* effectBase() override { return this; }
	ExtensionSystem& extensions() { return *extensions_; }
	OfxHostServices& ofxServices() { return *services_; }
	const OfxHostServices& ofxServices() const { return *services_; }
	bool attached() const noexcept { return services_ != nullptr; }

	/*! The parameter objects (phase 1). Valid once attached. */
	ParameterModel& parameters();
	/*! A parameter by ID or key, or null. `effect[kGain]` and `effect["gain"]` read the same. */
	Parameter* param(ParameterId id);
	Parameter* param(std::string_view key);
	Parameter* operator[](ParameterId id) { return param(id); }
	Parameter* operator[](std::string_view key) { return param(key); }
	/*! The instance's meta manager, or null when the manifest sets `manageMeta` to false. */
	MetaManager* meta();
	/*! The versioning feature. Valid once attached. Introduced in OfxGrip 0.5.0. */
	Versioning* versioning() { return versioning_; }
	/*! The former name of `versioning`. */
	VersioningExtension* versioningExtension() { return versioning_; }
	/*! The visibility rules, or null when the manifest sets `manageVisibility` to false. Introduced
	    in OfxGrip 0.5.0. */
	Visibility* visibility() { return visibility_; }
	/*! The former name of `visibility`. */
	VisibilityExtension* visibilityExtension() { return visibility_; }
	/*! The About menu, or null when the manifest declares none. Introduced in OfxGrip 0.5.0. */
	About* about() { return about_; }
	/*! The former name of `about`. */
	AboutExtension* aboutExtension() { return about_; }
	/*! The debug menu, or null where the manifest or the factory leaves it out. Introduced in
	    OfxGrip 0.5.0. */
	Debug* debug() { return debug_; }
	/*! The former name of `debug`. */
	DebugExtension* debugExtension() { return debug_; }
	/*! The instance tracker, or null without the manifest property `trackInstances`. */
	InstanceTracker* instanceTracker() { return instanceTracker_; }
	/*! The localization, or null without the manifest property `internationalize` or a string table in
	    the bundle. Introduced in OfxGrip 0.5.0. */
	Localization* localization() { return localization_; }
	/*! The former name of `localization`. */
	I18nExtension* i18nExtension() { return localization_; }
	/*! The analysis records and their pass, or null when the manifest asks for none. `analysis` gives
	    the records alone. Introduced in OfxGrip 0.5.0. */
	Analysis* analysisFeature() { return analysis_; }
	/*! The former name of `analysisFeature`. */
	AnalysisExtension* analysisExtension() { return analysis_; }
	/*! The physics bake, or null without the manifest property `physicsBake`. Introduced in OfxGrip
	    0.5.0. */
	PhysicsBake* physicsBake() { return physicsBake_; }
	/*! The former name of `physicsBake`. */
	PhysicsBakeExtension* physicsBakeExtension() { return physicsBake_; }
	/*! The licensing, or null when the manifest declares no provider. Introduced in OfxGrip 0.5.0. */
	Licensing* licensing() { return licensing_; }
	/*! The former name of `licensing`. */
	LicensingExtension* licensingExtension() { return licensing_; }
	/*! The framework extensions, or null when not loaded. */
	MetaExtension* metaExtension() { return metaExtension_; }
	PresetsExtension* presetsExtension() { return presetsExtension_; }
	RegressionExtension* regressionExtension() { return regressionExtension_; }
	/*! The instance channel relay, or null unless the manifest property `channel` is true.
	    Introduced in OfxGrip 0.5.0. */
	ChannelRelayExtension* channelRelay() { return channelRelay_; }
	/*! The telemetry extension, or null unless the manifest property `googleanalytics` names a
	    measurement identifier. Introduced in OfxGrip 0.5.0. */
	TelemetryExtension* telemetry() { return telemetry_; }
	/*! The preset service (phase 2). Valid once attached. */
	PresetManager& presets();
	/*! The analysis store, or null when the effect declares no analyzer and no `analysis`
	    property. */
	FrameData* analysis();
	/*! Runs the analysis pass over a clip (phase 2). Call from a parameter action. */
	AnalysisResult runAnalysis(const AnalysisRequest& request = {});
	/*! Writes a uniform draw in a Random parameter's range at `time`: the click of a
	    `ParameterSpec::rerollButton`. Introduced in OfxGrip 0.5.0. */
	Error rerollRandom(std::string_view key, Time time);
	/*! A click action: the work a push button runs when its `ParameterSpec::selector` names it. */
	using ClickAction = std::function<Error(ParameterId id, Time time)>;
	/*! Names a click action (FxGrip's configuration selector). A button whose selector names it
	    runs the action after `onParameterClicked`, in place of its default action: the analysis
	    pass of an Analyzer, the draw of a reroll button. An empty action removes the name.
	    Introduced in OfxGrip 0.5.0. */
	void setClickAction(std::string name, ClickAction action);
	/*! The click action registered under a name, or null. Introduced in OfxGrip 0.5.0. */
	const ClickAction* clickAction(std::string_view name) const;
	/*! The stored analysis record at or before a time, or none. */
	std::optional<Bytes> analysisRecordAt(Time time) const;
	/*! The string table the instance localizes with, when the manifest sets `internationalize`
	    and the bundle carries one. */
	const StringTable* stringTable() const;
	/*! Opens a parameter-edit window for writes outside a host callback (FxGrip's out-of-band
	    access). The window closes, and flushes when asked, when the returned scope ends. */
	EditScope edit(std::string_view name, bool flushOnClose = true) { return EditScope(services(), name, flushOnClose); }

	/*! Override points. Each default does nothing and returns success. */
	virtual void loadExtensions(ExtensionSystem& system);
	virtual Error onCreate();
	/*! Runs on creation when the document was saved by an older schema or plug-in version, after
	    the manifest's renames. Returning an error leaves the stored version unchanged so the
	    migration runs again on the next open. */
	virtual Error onMigrate(unsigned fromSchema, unsigned toSchema, Version fromVersion);
	/*! Computes one frame's analysis record (phase 2). Set `store` to keep `record` at the frame
	    index. The default stores nothing. */
	virtual Error onAnalyzeFrame(const ImageView& frame, Time time, long frameIndex, Bytes& record, bool& store);
	virtual Error onInstanceChanged(const ChangeEvent& change);
	virtual Error onParameterClicked(ParameterId id);
	virtual Error onBuildSnapshot(RenderSnapshotBuilder& builder, const RenderInfo& info);
	/*! Sets `handled` to answer the region of definition; otherwise the host default applies. */
	virtual Error onRegionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot, RectD& regionOfDefinition, bool& handled);
	/*! Sets `handled` to answer per-clip regions of interest. */
	virtual Error onRegionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot, std::map<std::string, RectD>& regions, bool& handled);
	/*! Names the frames a render at `time` reads from each input clip, for a temporal effect.
	    A clip left out reads the render time only. Set `handled` to answer. A retimer that does
	    not answer reads the frames on both sides of `RenderInfo::sourceTime`. Introduced in
	    OfxGrip 0.5.0. */
	virtual Error onFramesNeeded(Time time, const RenderSnapshot& snapshot, std::map<std::string, std::vector<FrameRange>>& frames, bool& handled);
	/*! Sets `identity` to pass a clip through. `clip` and `time` name the source. An empty
	    `clip` means `Source`, or the context's first clip where it has no `Source`. `time`
	    starts as the render time, or as `RenderInfo::sourceTime` in a retimer. */
	virtual Error onIsIdentity(const IsIdentityArgs& args, const RenderSnapshot& snapshot, std::string& clip, Time& time, bool& identity);
	virtual Error onClipPreferences(ClipPreferences& preferences, bool& handled);
	virtual Error onBeginSequenceRender(const SequenceRenderArgs& args);
	virtual Error onEndSequenceRender(const SequenceRenderArgs& args);
	/*! The render. Required. */
	virtual Error render(RenderContext& context) = 0;
	/*! The on-screen control of an instance, when the manifest property `overlay` is set. The
	    adapter creates it with the host's overlay interact and destroys it with the interact
	    (phase 3). The default returns none, which draws nothing. */
	virtual std::unique_ptr<OverlayControl> createOverlay(OverlayParameters& parameters);
	/*! A custom parameter's text between two keyframes, for a host that animates custom
	    parameters (`HostCapabilities::supportsCustomAnimation`). `amount` runs from 0 at the
	    `left` keyframe to 1 at the `right` one, and `time` is the frame asked for. The default
	    returns `interpolateCustomText(left, right, amount)`, which blends OfxGrip's dictionary,
	    path, and curve-set values and holds any other text. The host calls it on any thread,
	    including during a render, so an override reads no instance state that changes.
	    Introduced in OfxGrip 0.5.0. */
	virtual std::string interpolateCustom(const ParameterSpec& spec, std::string_view left, std::string_view right, double amount, Time time) const;

	/*! Adapter entry points. */
	void attach(std::unique_ptr<OfxHostServices> services, const CreateInstanceArgs& args);
	/*! The effect as the native dispatcher runs it, with the event bus as a component. Valid once
	    attached. Introduced in OfxGrip 0.5.0. */
	ImageEffect& nativeEffect() { return *native_; }
	/*! The effect behind an instance, or null when no manifest describes it. Introduced in OfxGrip
	    0.5.0. */
	static Effect* from(ImageEffect& instance) noexcept;
	/*! What `onCreate` returned. Introduced in OfxGrip 0.5.0. */
	const Error& creationError() const noexcept { return creationError_; }
	void setCreationError(Error error) { creationError_ = std::move(error); }
	/*! Fills a snapshot whose render information is set: timed reads of every state parameter,
	    then the subclass hook. Introduced in OfxGrip 0.5.0. */
	void fillSnapshot(RenderSnapshotBuilder& builder);
	/*! Builds the snapshot for a render: timed reads of every state parameter, the subclass hook,
	    then the `BuildSnapshot` event. */
	RenderSnapshot buildSnapshot(const RenderInfo& info);
	/*! Posts `Flush` so extensions persist, then commits persistence. */
	Error flush();

private:
	std::vector<ManifestFeature> makeFeatures();
	/*! Whether the framework runs a part that a manifest property can turn off. */
	bool manages(const char* property) const;
	void loadFrameworkExtensions();

	std::unique_ptr<EventBus> bus_;
	std::unique_ptr<OfxHostServices> services_;
	std::unique_ptr<ExtensionSystem> extensions_;
	std::unique_ptr<ImageEffect> native_;
	Error creationError_;
	std::unique_ptr<ParameterModel> parameters_;
	std::unique_ptr<PresetManager> presets_;
	MetaExtension* metaExtension_{nullptr};
	Versioning* versioning_{nullptr};
	Visibility* visibility_{nullptr};
	About* about_{nullptr};
	Debug* debug_{nullptr};
	InstanceTracker* instanceTracker_{nullptr};
	Localization* localization_{nullptr};
	Analysis* analysis_{nullptr};
	PhysicsBake* physicsBake_{nullptr};
	Licensing* licensing_{nullptr};
	PresetsExtension* presetsExtension_{nullptr};
	RegressionExtension* regressionExtension_{nullptr};
	ChannelRelayExtension* channelRelay_{nullptr};
	TelemetryExtension* telemetry_{nullptr};
	std::map<std::string, ClickAction, std::less<>> clickActions_;
	EffectManifest emptyManifest_;
};

/*! Creates instances and owns the manifest. */
class EffectFactory {
public:
	virtual ~EffectFactory() = default;
	virtual const EffectManifest& manifest() const = 0;
	virtual std::unique_ptr<Effect> create() = 0;
	/*! Edits the manifest before describe, for example to append an extension's parameters. */
	virtual void augmentManifest(EffectManifest& manifest) { (void)manifest; }
	/*! Whether the debug menu may exist. A release build overrides this to return false so a
	    manifest edit cannot re-enable it. */
	virtual bool allowsDebugFeatures() const { return true; }
	/*! The licensing provider the plug-in's instances share, created once from the manifest's
	    declaration through the registry. A store adapter overrides this to hand out its own. */
	virtual std::shared_ptr<LicensingProvider> licensingProvider();
	/*! The bus for the events that come before any instance exists. OpenFX describes a plug-in
	    on a descriptor, so these post here, once per registry slot, and never on an instance
	    bus. Subscribe in the factory's constructor.

	    - `Load` and `Unload`, around the host's load and unload actions (`Unload` in reverse
	      priority).
	    - `AddParameters` (a `ManifestEvent`), once per slot before the first describe.
	      Observers may append or edit the parameters the instances then bind to.
	    - `Describe` and `DescribeInContext` (a `DescribeEvent`).
	    - `ApiParameterAddPre` and `ApiParameterAdd` (an `ApiEvent` with `spec`), around each
	      parameter's definition in a context. A veto of the first leaves the parameter out.

	    A veto of `Load`, `AddParameters`, `Describe`, or `DescribeInContext` fails the action.
	    Introduced in OfxGrip 0.5.0. */
	EventBus& describeBus() noexcept { return describeBus_; }

private:
	EventBus describeBus_;
	std::shared_ptr<LicensingProvider> licensingProvider_;
	bool licensingProviderCreated_{false};
	std::mutex licensingMutex_;

public:
	virtual void onLoad(const HostProfile& profile, LogService& log)
	{
		(void)profile;
		(void)log;
	}
	virtual void onUnload() {}
};

/*! A factory that default-constructs an effect class. */
template <typename E>
class EffectFactoryFor final : public EffectFactory {
public:
	explicit EffectFactoryFor(EffectManifest manifest) : manifest_(std::move(manifest)) {}
	const EffectManifest& manifest() const override { return manifest_; }
	std::unique_ptr<Effect> create() override { return std::make_unique<E>(); }

private:
	EffectManifest manifest_;
};

OFXGRIP_NAMESPACE_END
