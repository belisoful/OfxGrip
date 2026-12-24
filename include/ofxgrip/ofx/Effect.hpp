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

/*! An input clip's image for one render. `connected` is false when the clip reported
    disconnected or returned no image (Q-RESOLVE-002). */
struct InputImage {
	std::string clip;
	/*! The frame the image holds: the render time, or the frame at or before
	    `RenderInfo::sourceTime` for a retimer's `Source`. Introduced in OfxGrip 0.5.0. */
	Time time{0};
	bool connected{false};
	ImageView view;
	GpuImage gpu;
	bool isGpu() const noexcept { return gpu.api != GpuApi::None; }
};

/*! What the render reads and writes. */
class RenderContext {
public:
	RenderContext(const RenderSnapshot& snapshotRef, const RenderArgs& argsRef, HostServices& servicesRef)
	: snapshot(snapshotRef), args(argsRef), services(servicesRef)
	{
	}

	const RenderSnapshot& snapshot;
	const RenderArgs& args;
	HostServices& services;
	ImageView output;
	GpuImage outputGpu;
	std::vector<InputImage> inputs;

	bool outputIsGpu() const noexcept { return outputGpu.api != GpuApi::None; }
	/*! The input for a clip name, or null. */
	const InputImage* input(std::string_view clip) const noexcept;
	/*! The first input, or null for a generator. */
	const InputImage* source() const noexcept { return inputs.empty() ? nullptr : &inputs.front(); }
	bool abortRequested() { return services.feedback().abortRequested(); }
	/*! Runs `work` over horizontal bands of the render window on the threading service, polling
	    abort between bands. */
	Error forEachBand(const std::function<void(const RectI& band)>& work, unsigned bandCount = 0);
	/*! The input for a clip at a frame. Introduced in OfxGrip 0.5.0.
	    @discussion At the time `input(clip)` holds, which is the render time outside a
	    retimer's `Source`, this is `input(clip)`. At another time the context asks
	    the host on the first call and holds the image until the render returns. Null when the
	    manifest declares no temporal access for the clip, the clip is unconnected, or the host
	    has no image. Safe on the bands of `forEachBand`. The effect names the frames it reads
	    in `Effect::onFramesNeeded`. */
	const InputImage* inputAt(std::string_view clip, Time time);

	/*! Fetches an input at another time. The adapter installs it. */
	using Fetcher = std::function<bool(std::string_view clip, Time time, InputImage& image)>;
	void setFetcher(Fetcher fetcher) { fetcher_ = std::move(fetcher); }

private:
	Fetcher fetcher_;
	std::mutex fetchMutex_;
	std::deque<InputImage> fetched_;
};

/*! The answers to the clip-preferences action. Empty optionals leave the host default. */
struct ClipPreferences {
	std::map<std::string, Components> components;
	std::map<std::string, BitDepth> depths;
	std::map<std::string, double> pixelAspects;
	std::optional<double> frameRate;
	std::optional<Field> fieldOrder;
	std::optional<Premultiplication> premultiplication;
	bool continuousSamples{false};
	bool frameVarying{false};
};

/*! `ClipPreferences`, after the effect's hook. An observer may edit `preferences` and set
    `handled`. Introduced in OfxGrip 0.5.0. */
struct ClipPreferencesEvent : Event {
	explicit ClipPreferencesEvent(ClipPreferences& answers) : Event(EventId::ClipPreferences), preferences(answers) {}
	ClipPreferences& preferences;
	bool handled{false};
};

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
	/*! The framework extensions, or null when not loaded. */
	MetaExtension* metaExtension() { return metaExtension_; }
	VisibilityExtension* visibilityExtension() { return visibilityExtension_; }
	VersioningExtension* versioningExtension() { return versioningExtension_; }
	PresetsExtension* presetsExtension() { return presetsExtension_; }
	AboutExtension* aboutExtension() { return aboutExtension_; }
	DebugExtension* debugExtension() { return debugExtension_; }
	AnalysisExtension* analysisExtension() { return analysisExtension_; }
	/*! The physics bake, loaded when the manifest sets the `physicsBake` property. */
	PhysicsBakeExtension* physicsBakeExtension() { return physicsBakeExtension_; }
	I18nExtension* i18nExtension() { return i18nExtension_; }
	InstanceTrackerExtension* instanceTracker() { return instanceTracker_; }
	RegressionExtension* regressionExtension() { return regressionExtension_; }
	/*! The instance channel relay, or null unless the manifest property `channel` is true.
	    Introduced in OfxGrip 0.5.0. */
	ChannelRelayExtension* channelRelay() { return channelRelay_; }
	/*! The telemetry extension, or null unless the manifest property `googleanalytics` names a
	    measurement identifier. Introduced in OfxGrip 0.5.0. */
	TelemetryExtension* telemetry() { return telemetry_; }
	/*! The licensing extension, or null when the manifest declares no provider (phase 3). */
	LicensingExtension* licensingExtension() { return licensingExtension_; }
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
	/*! Builds the snapshot for a render: timed reads of every state parameter, the subclass hook,
	    then the `BuildSnapshot` event. */
	RenderSnapshot buildSnapshot(const RenderInfo& info);
	/*! Posts `Flush` so extensions persist, then commits persistence. */
	Error flush();

private:
	void loadFrameworkExtensions();

	std::unique_ptr<EventBus> bus_;
	std::unique_ptr<OfxHostServices> services_;
	std::unique_ptr<ExtensionSystem> extensions_;
	std::unique_ptr<ParameterModel> parameters_;
	std::unique_ptr<PresetManager> presets_;
	MetaExtension* metaExtension_{nullptr};
	VisibilityExtension* visibilityExtension_{nullptr};
	VersioningExtension* versioningExtension_{nullptr};
	PresetsExtension* presetsExtension_{nullptr};
	AboutExtension* aboutExtension_{nullptr};
	DebugExtension* debugExtension_{nullptr};
	AnalysisExtension* analysisExtension_{nullptr};
	PhysicsBakeExtension* physicsBakeExtension_{nullptr};
	I18nExtension* i18nExtension_{nullptr};
	InstanceTrackerExtension* instanceTracker_{nullptr};
	RegressionExtension* regressionExtension_{nullptr};
	ChannelRelayExtension* channelRelay_{nullptr};
	LicensingExtension* licensingExtension_{nullptr};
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
