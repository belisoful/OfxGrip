// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Effect.hpp
	@brief The effect base a plug-in subclasses, the render context it renders into, and the
	       factory that creates instances.

	Introduced in OfxGrip 0.1.0. `Effect` is OfxGrip's `FxGripTileableEffect`. It is a native
	`ImageEffect` that a manifest describes. It owns the extension system, the event bus, and the
	host services, and it exposes FxGrip's override points for the author. Render receives a
	`RenderContext` holding the immutable snapshot, the action arguments, the output image, and
	the input images, and nothing else (D-002, D-003).
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/adapters/fxgrip/Events.hpp>
#include <ofxgrip/adapters/fxgrip/Extension.hpp>
#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/adapters/fxgrip/Manifest.hpp>
#include <ofxgrip/adapters/fxgrip/About.hpp>
#include <ofxgrip/adapters/fxgrip/AnalysisExtension.hpp>
#include <ofxgrip/adapters/fxgrip/PhysicsBakeExtension.hpp>
#include <ofxgrip/adapters/fxgrip/SceneExtension.hpp>
#include <ofxgrip/adapters/fxgrip/ChannelRelay.hpp>
#include <ofxgrip/adapters/fxgrip/Debug.hpp>
#include <ofxgrip/adapters/fxgrip/I18n.hpp>
#include <ofxgrip/adapters/fxgrip/InstanceTracker.hpp>
#include <ofxgrip/adapters/fxgrip/Licensing.hpp>
#include <ofxgrip/adapters/fxgrip/Regression.hpp>
#include <ofxgrip/adapters/fxgrip/MetaExtension.hpp>
#include <ofxgrip/core/Overlay.hpp>
#include <ofxgrip/adapters/fxgrip/Parameters.hpp>
#include <ofxgrip/adapters/fxgrip/Presets.hpp>
#include <ofxgrip/ofx/effect/RenderSnapshot.hpp>
#include <ofxgrip/adapters/fxgrip/Telemetry.hpp>
#include <ofxgrip/adapters/fxgrip/VersioningExtension.hpp>
#include <ofxgrip/adapters/fxgrip/VisibilityExtension.hpp>
#include <ofxgrip/ofx/api/Actions.hpp>
#include <ofxgrip/adapters/fxgrip/Analysis.hpp>
#include <ofxgrip/adapters/fxgrip/OfxHostServices.hpp>
#include <ofxgrip/ofx/effect/ClipPreferences.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>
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

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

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

class ManifestPlugin;
struct ManifestFeature;

/*! The effect base. */
class Effect : public ImageEffect, public EffectHost {
public:
	Effect();
	~Effect() override;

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
	/*! Replaces a parameter's keyframes with values placed over the effect's duration: a preset
	    animation, such as a fade or a dip. Call it where the host accepts parameter writes.
	    @param values The values in time order, at least one.
	    @param fractions The place of each value from 0, the effect's first frame, through 1, its last.
	        They increase, one for each value. Empty spreads the values evenly, and one value goes at
	        the start.
	    @param key A Float, Percent, Angle, or Int parameter that animates.
	    @param undoName The name of the undo step. It opens an edit scope, which a write outside a host
	        action needs. Empty opens none, for a parameter action and for a caller with its own scope.
	    @discussion Wrong arguments and an effect without a duration give `InvalidParameter`, and the
	    keyframes stay, as they do where no write is allowed (`WrongPhase`). A write the host refuses gives the host's error, and the keyframes written so far
	    stay. OpenFX gives a keyframe no interpolation, so the host chooses it. Introduced in
	    OfxGrip 0.5.0. */
	Error setKeyframeValues(std::string_view key, const std::vector<double>& values, const std::vector<double>& fractions = {}, std::string_view undoName = {});
	/*! Removes every keyframe of a parameter. The host decides the value that remains. Introduced in
	    OfxGrip 0.5.0. */
	Error removeKeyframes(std::string_view key);
	/*! A click action: the work a push button runs when its `ParameterSpec::selector` names it. */
	using ClickAction = std::function<Error(ParameterId id, Time time)>;
	/*! Names a click action (FxGrip's configuration selector). A button whose selector names it
	    runs the action after `onParameterClicked`, in place of its default action: the analysis
	    pass of an Analyzer, the draw of a reroll button. An empty action removes the name.
	    Introduced in OfxGrip 0.5.0. */
	void setClickAction(std::string name, ClickAction action);
	/*! The click action registered under a name, or null. Introduced in OfxGrip 0.5.0. */
	const ClickAction* clickAction(std::string_view name) const;
	/*! A change action: the work a parameter runs on a change of its value when its
	    `ParameterSpec::selector` names it. */
	using ChangeAction = std::function<Error(ParameterId id, Time time)>;
	/*! Names a change action (FxGrip's `manage` selector). It runs after `onInstanceChanged`, for a
	    change the user or the effect made, and not when the playhead moves. An action that writes
	    its own parameter runs again. An empty action removes the name. Introduced in OfxGrip 0.5.0. */
	void setChangeAction(std::string name, ChangeAction action);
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
	/*! A custom parameter's text between two keyframes, for a host that animates custom
	    parameters (`HostCapabilities::supportsCustomAnimation`). `amount` runs from 0 at the
	    `left` keyframe to 1 at the `right` one, and `time` is the frame asked for. The default
	    returns `interpolateCustomText(left, right, amount)`, which blends OfxGrip's dictionary,
	    path, and curve-set values and holds any other text. The host calls it on any thread,
	    including during a render, so an override reads no instance state that changes.
	    Introduced in OfxGrip 0.5.0. */
	virtual std::string interpolateCustom(const ParameterSpec& spec, std::string_view left, std::string_view right, double amount, Time time) const;

	/*! The effect as the native layer runs it. Introduced in OfxGrip 0.5.0. */
	ImageEffect& nativeEffect() noexcept { return *this; }
	/*! The effect behind an instance, or null when no manifest describes it. Introduced in OfxGrip
	    0.5.0. */
	static Effect* from(ImageEffect& instance) noexcept;
	/*! What `onCreate` returned. Introduced in OfxGrip 0.5.0. */
	const Error& creationError() const noexcept { return creationError_; }
	/*! Builds the snapshot for a render: timed reads of every state parameter, the subclass hook,
	    then the `BuildSnapshot` event. */
	RenderSnapshot buildSnapshot(const RenderInfo& info) { return snapshotFor(info); }

protected:
	/*! Adds native components, for a base class between this one and an effect. A component of
	    priority 0 is created before the event bus and `onCreate`. Introduced in OfxGrip 0.5.0. */
	virtual void prepareContext(ContextDescriptor& context) { (void)context; }

private:
	friend class EventBusComponent;
	friend class ManifestPlugin;
	void setPlugin(std::shared_ptr<ManifestPlugin> plugin) { plugin_ = std::move(plugin); }
	/*! Makes the host services, the models, and the framework extensions of an instance. Returns the
	    features the event bus runs. */
	std::vector<ManifestFeature> attach();

	/*! The native hooks. The manifest describes the effect, and the override points above answer. */
	void describe(EffectDescriptor& effect) override;
	void describeInContext(ContextDescriptor& context) override;
	Error created() override;
	Error creationStatus() const override { return creationError_; }
	Error changed(const InstanceChangedArgs& change) override;
	void readParameters(RenderSnapshotBuilder& builder, Time time) override;
	void buildSnapshot(RenderSnapshotBuilder& builder) override;
	std::optional<RectD> regionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot) override;
	std::optional<ClipRegions> regionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot) override;
	std::optional<ClipFrames> framesNeeded(Time time, const RenderSnapshot& snapshot) override;
	std::optional<Identical> identity(const IsIdentityArgs& args, const RenderSnapshot& snapshot) override;
	std::optional<ClipPreferences> clipPreferences() override;
	Error sequenceBegan(const SequenceRenderArgs& args) override;
	Error sequenceEnded(const SequenceRenderArgs& args) override;
	Error render(RenderFrame& frame) override;
	std::string interpolateCustom(const ParamDeclaration& param, const std::string& left, const std::string& right, double amount, Time time) override;

	Error clicked(const ParameterSpec& spec, const InstanceChangedArgs& change);
	std::vector<ManifestFeature> makeFeatures();
	/*! Whether the framework runs a part that a manifest property can turn off. */
	bool manages(const char* property) const;
	void loadFrameworkExtensions();

	std::shared_ptr<ManifestPlugin> plugin_;
	std::unique_ptr<EventBus> bus_;
	std::unique_ptr<OfxHostServices> services_;
	std::unique_ptr<ExtensionSystem> extensions_;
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
	std::map<std::string, ChangeAction, std::less<>> changeActions_;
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

/*! Registers an effect. `PluginRegistry::registerFactory` calls it. Returns the slot index of the current major version, or -1 when the bundle
    is full or has the identifier already.
    @discussion Each entry of the manifest's `deprecatedMajors` takes a further slot that shares the
    factory, so a host loads the plug-in record a saved project names (OpenFX keys plug-ins by
    identifier and major). */
int registerEffectFactory(std::unique_ptr<EffectFactory> factory);

OFXGRIP_FXGRIP_NAMESPACE_END
