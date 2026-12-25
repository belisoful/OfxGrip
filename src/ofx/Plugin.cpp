// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/Plugin.hpp>

#include <ofxgrip/core/CustomInterpolation.hpp>

#include <ofxgrip/ofx/Descriptor.hpp>
#include <ofxgrip/ofx/Interact.hpp>
#include <ofxgrip/ofx/ResolveExtensions.hpp>

#include <ofxgrip/ofx/api/HostProbe.hpp>

#include "effect/BinaryState.hpp"
#include "effect/InstanceActions.hpp"
#include "effect/LiveInstances.hpp"

#include "ofxColour.h"
#include "ofxGPURender.h"
#include "ofxImageEffect.h"
#include "ofxInteract.h"
#include "ofxParam.h"

#include <atomic>
#include <cstring>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

// ---- PluginSlot ---------------------------------------------------------------------------------

/*! One registered effect: its factory, its `OfxPlugin` record, and everything the bundle keeps
    for it across actions. */
class PluginSlot final : public EntrySlot {
public:
	~PluginSlot() override
	{
		// A slot that ends loaded belongs to a host that skipped the unload action. It leaves
		// the device state alone, because this can be a static destructor.
		if (loaded_) {
			pluginAbandoned();
		}
	}
	/*! `major` is 0 for the current version; a deprecated major gets its own slot whose manifest
	    carries that major and no deprecation list. */
	PluginSlot(int index, std::shared_ptr<EffectFactory> factory, unsigned major)
	: factory_(std::move(factory)), manifest_(factory_->manifest()), identifier_(manifest_.identity.ofxId), logger_(manifest_.identity.ofxId)
	{
		factory_->augmentManifest(manifest_);
		if (major != 0) {
			manifest_.version.major = major;
			manifest_.deprecatedMajors.clear();
		}
		std::memset(&plugin_, 0, sizeof plugin_);
		plugin_.pluginApi = kOfxImageEffectPluginApi;
		plugin_.apiVersion = kOfxImageEffectPluginApiVersion;
		plugin_.pluginIdentifier = identifier_.c_str();
		plugin_.pluginVersionMajor = manifest_.version.major;
		plugin_.pluginVersionMinor = manifest_.version.minor;
		plugin_.setHost = detail::setHostTrampoline(index);
		plugin_.mainEntry = detail::mainEntryTrampoline(index);
		interactEntry_ = detail::interactEntryTrampoline(index);
		customInterpolation_ = detail::customInterpolationTrampoline(index);
	}

	OfxPlugin* plugin() noexcept override { return &plugin_; }
	const std::string& identifier() const noexcept override { return identifier_; }
	unsigned major() const noexcept { return manifest_.version.major; }

	void setHost(OfxHost* host) noexcept override { host_ = host; }

	OfxStatus mainEntry(const char* action, const void* handle, OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs) noexcept override
	{
		// The single catch boundary: nothing propagates past here.
		try {
			return dispatch(parseAction(action), action, handle, inArgs, outArgs);
		} catch (const OfxGripException& e) {
			logger_.error(std::string("Action ") + (action ? action : "?") + " failed: " + e.error().describe());
			return errorToStatus(e.error());
		} catch (const std::exception& e) {
			logger_.error(std::string("Action ") + (action ? action : "?") + " threw: " + e.what());
			return kOfxStatFailed;
		} catch (...) {
			logger_.error(std::string("Action ") + (action ? action : "?") + " threw an unknown exception");
			return kOfxStatFailed;
		}
	}

	/*! The overlay interact's actions, with their own catch boundary. */
	OfxStatus interactEntry(const char* action, const void* handle, OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs) noexcept override
	{
		try {
			return interactDispatch(parseAction(action), handle, inArgs, outArgs);
		} catch (const OfxGripException& e) {
			logger_.error(std::string("Interact action ") + (action ? action : "?") + " failed: " + e.error().describe());
			return errorToStatus(e.error());
		} catch (const std::exception& e) {
			logger_.error(std::string("Interact action ") + (action ? action : "?") + " threw: " + e.what());
			return kOfxStatFailed;
		} catch (...) {
			logger_.error(std::string("Interact action ") + (action ? action : "?") + " threw an unknown exception");
			return kOfxStatFailed;
		}
	}

	/*! The host's request for a custom parameter's value between two keyframes, with its own
	    catch boundary. An instance this slot does not know blends with the default. */
	OfxStatus customInterpolation(OfxParamSetHandle paramSet, OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs) noexcept override
	{
		try {
			const PropertySet in(suites_.property, inArgs);
			const PropertySet out(suites_.property, outArgs);
			if (!in.valid() || !out.valid()) {
				return kOfxStatErrBadHandle;
			}
			const std::string name = in.getString(kOfxPropName, std::string(), 0);
			const std::string left = in.getString(kOfxParamPropCustomValue, std::string(), 0);
			const std::string right = in.getString(kOfxParamPropCustomValue, std::string(), 1);
			const double amount = in.getDouble(kOfxParamPropInterpolationAmount, 0.0, 0);
			const Time time = in.getDouble(kOfxPropTime, 0.0, 0);
			std::string value;
			{
				const LiveInstances<Effect>::Use live(effects_, paramSet);
				const ParameterSpec* spec = manifest_.find(std::string_view(name));
				if (live.effect() != nullptr && spec != nullptr) {
					value = live.effect()->interpolateCustom(*spec, left, right, amount, time);
				} else {
					value = interpolateCustomText(left, right, amount);
				}
			}
			if (Error e = out.setString(kOfxParamPropCustomValue, value)) {
				return errorToStatus(e);
			}
			return kOfxStatOK;
		} catch (const std::exception& e) {
			logger_.error(std::string("Custom interpolation threw: ") + e.what());
			return kOfxStatFailed;
		} catch (...) {
			logger_.error("Custom interpolation threw an unknown exception");
			return kOfxStatFailed;
		}
	}

private:
	/*! The property set of an interact descriptor or instance. */
	PropertySet interactProperties(const void* handle)
	{
		OfxPropertySetHandle props = nullptr;
		if (handle == nullptr || suites_.interact == nullptr || suites_.interact->interactGetPropertySet == nullptr) {
			return {};
		}
		if (suites_.interact->interactGetPropertySet(static_cast<OfxInteractHandle>(const_cast<void*>(handle)), &props) != kOfxStatOK) {
			return {};
		}
		return PropertySet(suites_.property, props);
	}

	OfxStatus interactDispatch(Action action, const void* handle, OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs)
	{
		PropertySet props = interactProperties(handle);
		PropertySet in(suites_.property, inArgs);
		PropertySet out(suites_.property, outArgs);
		switch (action) {
		case Action::Describe:
			if (props.valid()) {
				props.trySetInt(kOfxInteractPropHasAlpha, 0);
				props.trySetInt(kOfxInteractPropBitDepth, 8);
			}
			return kOfxStatOK;
		case Action::CreateInstance: {
			if (!props.valid()) {
				return kOfxStatErrBadHandle;
			}
			Effect* effect = effectFor(props.getPointer(kOfxPropEffectInstance).value_or(nullptr));
			if (effect == nullptr) {
				logger_.warning("An overlay interact was created for an unknown effect instance");
				return kOfxStatErrBadHandle;
			}
			auto interact = std::make_unique<OverlayInteract>(std::make_unique<EffectOverlayOwner>(*effect), const_cast<void*>(handle));
			if (!interact->hasControl()) {
				return kOfxStatOK;
			}
			if (Error e = props.setPointer(kOfxPropInstanceData, interact.get())) {
				return errorToStatus(e);
			}
			interact.release();
			return kOfxStatOK;
		}
		case Action::DestroyInstance: {
			auto* interact = static_cast<OverlayInteract*>(props.getPointer(kOfxPropInstanceData).value_or(nullptr));
			if (interact != nullptr) {
				props.setPointer(kOfxPropInstanceData, nullptr);
				delete interact;
			}
			return kOfxStatOK;
		}
		case Action::InteractDraw:
		case Action::InteractPenMotion:
		case Action::InteractPenDown:
		case Action::InteractPenUp:
		case Action::InteractKeyDown:
		case Action::InteractKeyUp:
		case Action::InteractKeyRepeat:
		case Action::InteractGainFocus:
		case Action::InteractLoseFocus: {
			auto* interact = static_cast<OverlayInteract*>(props.getPointer(kOfxPropInstanceData).value_or(nullptr));
			if (interact == nullptr) {
				return kOfxStatReplyDefault;
			}
			return interact->dispatch(action, in, out);
		}
		default:
			return kOfxStatReplyDefault;
		}
	}

	static OfxStatus statusOf(const Error& e) noexcept { return e.ok() || e.isCancellation() ? kOfxStatOK : errorToStatus(e); }

	Effect* effectFor(const void* handle)
	{
		auto effectHandle = static_cast<OfxImageEffectHandle>(const_cast<void*>(handle));
		OfxPropertySetHandle props = nullptr;
		if (effectHandle == nullptr || suites_.imageEffect->getPropertySet(effectHandle, &props) != kOfxStatOK) {
			return nullptr;
		}
		PropertySet p(suites_.property, props);
		return static_cast<Effect*>(p.getPointer(kOfxPropInstanceData).value_or(nullptr));
	}

	OfxStatus dispatch(Action action, const char* actionName, const void* handle, OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs)
	{
		PropertySet in(suites_.property, inArgs);
		PropertySet out(suites_.property, outArgs);
		switch (action) {
		case Action::Load:
			return load();
		case Action::Unload:
			return unload();
		case Action::Describe:
			return describe(static_cast<OfxImageEffectHandle>(const_cast<void*>(handle)));
		case Action::DescribeInContext:
			return describeInContext(static_cast<OfxImageEffectHandle>(const_cast<void*>(handle)), in);
		case Action::CreateInstance:
			return createInstance(static_cast<OfxImageEffectHandle>(const_cast<void*>(handle)));
		default:
			break;
		}

		Effect* effect = effectFor(handle);
		if (effect == nullptr) {
			if (action == Action::Unknown) {
				logger_.debug(std::string("Unknown action without instance: ") + (actionName ? actionName : "?"));
				return kOfxStatReplyDefault;
			}
			logger_.warning(std::string("Action ") + actionString(action) + " arrived without an instance");
			return kOfxStatErrBadHandle;
		}
		if (action != Action::DestroyInstance) {
			effect->ofxServices().host().requestPendingSync(action);
		}

		switch (action) {
		case Action::DestroyInstance:
			return destroyInstance(effect);
		case Action::InstanceChanged:
			return instanceChanged(*effect, in);
		case Action::BeginInstanceChanged:
		case Action::EndInstanceChanged:
		case Action::SyncPrivateData:
		case Action::PurgeCaches:
		case Action::GetRegionOfDefinition:
		case Action::GetRegionsOfInterest:
		case Action::GetClipPreferences:
		case Action::GetFramesNeeded:
		case Action::IsIdentity:
		case Action::BeginSequenceRender:
		case Action::EndSequenceRender:
		case Action::Render:
			return actions_.dispatch(action, effect->nativeEffect(), in, out);
		case Action::GetTimeDomain:
		case Action::BeginInstanceEdit:
		case Action::EndInstanceEdit:
		case Action::GetOutputColourspace:
		case Action::OpenGLContextAttached:
		case Action::OpenGLContextDetached:
		case Action::InteractDraw:
		case Action::InteractPenMotion:
		case Action::InteractPenDown:
		case Action::InteractPenUp:
		case Action::InteractKeyDown:
		case Action::InteractKeyUp:
		case Action::InteractKeyRepeat:
		case Action::InteractGainFocus:
		case Action::InteractLoseFocus:
		case Action::Dialog:
			return kOfxStatReplyDefault;
		default:
			logger_.debug(std::string("Unhandled action: ") + (actionName ? actionName : "?"));
			return kOfxStatReplyDefault;
		}
	}

	OfxStatus load()
	{
		if (host_ == nullptr) {
			logger_.error("Load arrived before setHost");
			return kOfxStatErrMissingHostFeature;
		}
		if (Error e = suites_.fetch(host_)) {
			logger_.error("Load failed: " + e.describe());
			return kOfxStatErrMissingHostFeature;
		}
		profile_ = probeHost(suites_);
		logger_.info("Loaded " + identifier_ + " " + manifest_.version.toString() + " in host\n" + profile_.describe());
		factory_->onLoad(profile_, logger_);
		PlainEvent loadEvent(EventId::Load);
		if (Error e = factory_->describeBus().post(loadEvent)) {
			logger_.error("Load vetoed: " + e.describe());
			return errorToStatus(e);
		}
		// The slot describes from its own copy of the manifest, taken at registration. A GPU
		// path the factory withdrew at load is withdrawn here too.
		const Capabilities& declared = factory_->manifest().capabilities;
		manifest_.capabilities.metalRender = manifest_.capabilities.metalRender && declared.metalRender;
		manifest_.capabilities.openCLRender = manifest_.capabilities.openCLRender && declared.openCLRender;
		manifest_.capabilities.cudaRender = manifest_.capabilities.cudaRender && declared.cudaRender;
		manifest_.capabilities.cudaStream = manifest_.capabilities.cudaStream && declared.cudaStream;
		if (!loaded_) {
			pluginLoaded();
		}
		loaded_ = true;
		return kOfxStatOK;
	}

	OfxStatus unload()
	{
		if (loaded_) {
			PlainEvent unloadEvent(EventId::Unload);
			factory_->describeBus().post(unloadEvent, true);
			factory_->onUnload();
			if (pluginUnloaded()) {
				// Written after the release returns, so the line shows the drivers let go.
				logger_.info("Unload: the binary's last plug-in released the GPU device state");
			}
		}
		loaded_ = false;
		return kOfxStatOK;
	}

	OfxStatus describe(OfxImageEffectHandle descriptor)
	{
		if (!loaded_) {
			// Some hosts describe without a preceding load; fetch now.
			if (load() != kOfxStatOK) {
				return kOfxStatErrMissingHostFeature;
			}
		}
		if (!parametersAdded_) {
			// Once per slot: the instances bind to this copy of the manifest.
			parametersAdded_ = true;
			ManifestEvent added(EventId::AddParameters, manifest_.parameters);
			if (Error e = factory_->describeBus().post(added)) {
				logger_.error("Adding parameters was vetoed: " + e.describe());
				return errorToStatus(e);
			}
			manifest_.applyTargetPresetDefaults();
		}
		if (Error e = manifest_.validate()) {
			logger_.error("Manifest is invalid: " + e.describe());
			return kOfxStatFailed;
		}
		DescribeEvent described(EventId::Describe, manifest_.identity.kind);
		if (Error e = factory_->describeBus().post(described)) {
			logger_.error("Describe was vetoed: " + e.describe());
			return errorToStatus(e);
		}
		OfxPropertySetHandle props = nullptr;
		if (suites_.imageEffect->getPropertySet(descriptor, &props) == kOfxStatOK) {
			bundlePath_ = PropertySet(suites_.property, props).getString(kOfxPluginPropFilePath, std::string(), 0);
		}
		localized_.reset();
		if (manifest_.property("internationalize", false)) {
			if (std::optional<StringTable> table = findStringTable(bundlePath_, preferredLanguages())) {
				localized_ = std::make_unique<EffectManifest>(manifest_);
				localizeManifest(*localized_, *table);
			}
		}
		LoweringReport report;
		if (Error e = lowerEffectDescriptor(describedManifest(), profile_, suites_, descriptor, report, interactEntry_)) {
			logger_.error("Describe failed: " + e.describe());
			return errorToStatus(e);
		}
		for (const std::string& name : report.rejectedProperties) {
			profile_.extensionPropertyAccepted[name] = false;
			logger_.debug("Descriptor property rejected by the host: " + name);
		}
		for (const std::string& warning : report.warnings) {
			logger_.warning(warning);
		}
		return kOfxStatOK;
	}

	OfxStatus describeInContext(OfxImageEffectHandle descriptor, const PropertySet& in)
	{
		EffectKind context = manifest_.identity.kind;
		if (!parseOfxContext(in.getString(kOfxImageEffectPropContext, std::string(), 0), context)) {
			logger_.warning("Describe-in-context with an unknown context; using the manifest kind");
		}
		DescribeEvent described(EventId::DescribeInContext, context);
		if (Error e = factory_->describeBus().post(described)) {
			logger_.error("Describe-in-context was vetoed: " + e.describe());
			return errorToStatus(e);
		}
		LoweringReport report;
		LoweringContext lowering;
		lowering.bundlePath = bundlePath_;
		lowering.userSupportDirectory = defaultUserSupportDirectory(identifier_);
		lowering.debugAllowed = factory_->allowsDebugFeatures();
		lowering.customInterpolation = customInterpolation_;
		lowering.bus = &factory_->describeBus();
		if (Error e = lowerContextDescriptor(describedManifest(), profile_, suites_, descriptor, context, report, lowering)) {
			logger_.error("Describe-in-context failed: " + e.describe());
			return errorToStatus(e);
		}
		for (const std::string& omitted : report.omitted) {
			logger_.info("Parameter omitted: " + omitted);
		}
		for (const std::string& warning : report.warnings) {
			logger_.warning(warning);
		}
		for (const std::string& name : report.rejectedProperties) {
			profile_.extensionPropertyAccepted[name] = false;
		}
		return kOfxStatOK;
	}

	OfxStatus createInstance(OfxImageEffectHandle handle)
	{
		std::unique_ptr<Effect> effect = factory_->create();
		if (!effect) {
			return kOfxStatErrMemory;
		}
		Identity identity;
		identity.pluginId = identifier_;
		identity.pluginUuid = manifest_.identity.uuid;
		identity.pluginVersion = manifest_.version;
		identity.instanceId = identifier_ + "#" + std::to_string(++instanceCounter_);
		identity.bundlePath = bundlePath_;
		auto services = std::make_unique<OfxHostServices>(suites_, profile_, manifest_, identity, effect->bus(), logger_, handle);
		services->setDebugFeaturesAllowed(factory_->allowsDebugFeatures());
		services->setLicensingProvider(factory_->licensingProvider());
		const HostInstance::PhaseScope scope(Phase::CreateInstance);
		if (Error e = services->bind()) {
			logger_.error("Create instance failed: " + e.describe());
			return errorToStatus(e);
		}
		services->repairFontMenus();
		OfxPropertySetHandle props = nullptr;
		if (suites_.imageEffect->getPropertySet(handle, &props) != kOfxStatOK) {
			return kOfxStatErrBadHandle;
		}
		const CreateInstanceArgs args = readCreateInstanceArgs(PropertySet(suites_.property, props));
		effect->attach(std::move(services), args);
		if (Error e = PropertySet(suites_.property, props).setPointer(kOfxPropInstanceData, effect.get())) {
			logger_.error("Cannot store the instance pointer: " + e.describe());
			return errorToStatus(e);
		}
		Effect* raw = effect.release();
		OfxParamSetHandle paramSet = nullptr;
		if (suites_.imageEffect->getParamSet(handle, &paramSet) == kOfxStatOK && paramSet != nullptr) {
			effects_.add(paramSet, raw);
		}
		struct Rollback {
			PluginSlot& slot;
			Effect* effect;
			~Rollback()
			{
				if (effect != nullptr) {
					slot.release(effect);
				}
			}
		} rollback{*this, raw};
		if (Error e = actions_.create(raw->nativeEffect())) {
			logger_.error("Create instance failed: " + e.describe());
			return errorToStatus(e);
		}
		rollback.effect = nullptr;
		if (raw->creationError()) {
			logger_.error("onCreate failed: " + raw->creationError().describe());
		}
		return statusOf(raw->creationError());
	}

	OfxStatus destroyInstance(Effect* effect)
	{
		{
			const HostInstance::PhaseScope scope(Phase::Destroy);
			InstanceActions::destroy(effect->nativeEffect());
		}
		release(effect);
		return kOfxStatOK;
	}

	/*! Ends the host's ways to reach an instance, and deletes it. */
	void release(Effect* effect)
	{
		OfxPropertySetHandle props = nullptr;
		if (suites_.imageEffect->getPropertySet(effect->ofxServices().instanceHandle(), &props) == kOfxStatOK) {
			PropertySet(suites_.property, props).setPointer(kOfxPropInstanceData, nullptr);
		}
		effects_.remove(effect);
		delete effect;
	}

	OfxStatus instanceChanged(Effect& effect, const PropertySet& in)
	{
		OfxHostServices& services = effect.ofxServices();
		const HostInstance::PhaseScope scope(Phase::InstanceChanged);
		const InstanceChangedArgs args = readInstanceChangedArgs(in);
		if (!args.isClip) {
			const ParameterId id = services.parameters().idForKey(args.name);
			if (id == kParameterIdNone) {
				// Q-RESOLVE-035: hosts report names the plug-in never declared.
				logger_.debug("Change for an unknown name ignored: " + args.name);
				return kOfxStatOK;
			}
			if (args.reason == ChangeReason::PluginEdited && services.isWriting(id)) {
				// Q-RESOLVE-039: the host reports the plug-in's own write inside paramSetValue.
				// Other hosts send nothing, so the effect hears nothing here either.
				return kOfxStatOK;
			}
			const ParameterSpec* spec = services.parameters().spec(id);
			if (spec != nullptr && spec->type == ParameterType::FontMenu) {
				services.recordFontFamily(id);
			}
		}
		return actions_.changed(effect.nativeEffect(), args);
	}

	/*! The manifest the host sees at describe: the authored one, or its localized copy. */
	const EffectManifest& describedManifest() const noexcept { return localized_ ? *localized_ : manifest_; }

	std::shared_ptr<EffectFactory> factory_;
	EffectManifest manifest_;
	std::unique_ptr<EffectManifest> localized_;
	std::string identifier_;
	FileLogger logger_;
	InstanceActions actions_{logger_};
	OfxPlugin plugin_{};
	OfxPluginEntryPoint* interactEntry_{nullptr};
	OfxCustomParamInterpFuncV1* customInterpolation_{nullptr};
	LiveInstances<Effect> effects_;
	OfxHost* host_{nullptr};
	Suites suites_;
	HostProfile profile_;
	bool loaded_{false};
	std::string bundlePath_;
	std::atomic<unsigned> instanceCounter_{0};
	bool parametersAdded_{false};
};

int PluginRegistry::registerFactory(std::unique_ptr<EffectFactory> factory)
{
	if (!factory) {
		return -1;
	}
	const EffectManifest& manifest = factory->manifest();
	std::vector<unsigned> majors{0};
	for (unsigned major : manifest.deprecatedMajors) {
		if (major != 0 && major < manifest.version.major) {
			majors.push_back(major);
		}
	}
	const std::string id = manifest.identity.ofxId;
	const std::shared_ptr<EffectFactory> shared(std::move(factory));
	return add(id, majors.size(), [&](int index, std::size_t i) { return std::make_unique<PluginSlot>(index, shared, majors[i]); });
}

OFXGRIP_NAMESPACE_END
