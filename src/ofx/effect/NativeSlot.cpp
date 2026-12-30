// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/Registration.hpp>

#include "BinaryState.hpp"
#include "EffectInstance.hpp"
#include "InstanceActions.hpp"
#include "LiveInstances.hpp"

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/CustomInterpolation.hpp>
#include <ofxgrip/core/PathText.hpp>
#include <ofxgrip/core/Plist.hpp>
#include <ofxgrip/ofx/host/HostProbe.hpp>
#include <ofxgrip/ofx/api/SuiteApi.hpp>
#include <ofxgrip/ofx/effect/DialogRequest.hpp>
#include <ofxgrip/ofx/effect/FileLogger.hpp>
#include <ofxgrip/ofx/effect/Lowering.hpp>
#include <ofxgrip/ofx/interact/OverlayInteract.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <exception>
#include <map>
#include <mutex>

OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! The blob of the normalized defaults that were converted to pixels (Q-RESOLVE-005). */
constexpr const char* kPlacedDefaultsKey = "ofxgrip.placedDefaults";

Bytes encodePlacedDefaults(const PlacedDefaults& placed)
{
	Bytes data;
	ByteWriter w(data);
	w.u32(static_cast<std::uint32_t>(placed.size()));
	for (const auto& [name, entry] : placed) {
		w.str(name);
		w.f64(entry.size.x);
		w.f64(entry.size.y);
		w.u32(static_cast<std::uint32_t>(entry.values.size()));
		for (const double value : entry.values) {
			w.f64(value);
		}
	}
	return data;
}

PlacedDefaults decodePlacedDefaults(const Bytes& data)
{
	PlacedDefaults placed;
	ByteReader r(data);
	std::uint32_t count = 0;
	if (!r.u32(count)) {
		return placed;
	}
	for (std::uint32_t i = 0; i < count; ++i) {
		std::string name;
		PlacedDefault entry;
		std::uint32_t values = 0;
		if (!r.str(name) || !r.f64(entry.size.x) || !r.f64(entry.size.y) || !r.u32(values) || values > 3) {
			break;
		}
		entry.values.resize(values);
		for (double& value : entry.values) {
			if (!r.f64(value)) {
				return placed;
			}
		}
		placed[name] = std::move(entry);
	}
	return placed;
}

/*! The overlay's access to the parameters of a native effect. */
class NativeOverlayParameters final : public OverlayParameters {
public:
	explicit NativeOverlayParameters(ImageEffect& effect) : effect_(effect) {}
	bool getPoint(ParameterId id, Time time, Point2D& out) override
	{
		Value value;
		if (effect_.params().read(id, time, value)) {
			return false;
		}
		if (const Point2D* p = value.tryAs<Point2D>()) {
			out = *p;
			return true;
		}
		if (const Point3D* p = value.tryAs<Point3D>()) {
			out = {p->x, p->y};
			return true;
		}
		return false;
	}
	bool setPoint(ParameterId id, Time time, const Point2D& value) override
	{
		const ParamDeclaration* d = effect_.params().declaration(id);
		if (d != nullptr && paramDimensions(d->type) == 3) {
			Value current;
			if (effect_.params().read(id, time, current) || !current.is<Point3D>()) {
				return false;
			}
			return write(id, time, Value(Point3D{value.x, value.y, current.as<Point3D>().z}));
		}
		return write(id, time, Value(value));
	}
	bool getNumber(ParameterId id, Time time, double& out) override
	{
		const ParamDeclaration* d = effect_.params().declaration(id);
		Value value;
		if (d == nullptr || paramDimensions(d->type) != 1 || effect_.params().read(id, time, value)) {
			return false;
		}
		out = value.toDouble();
		return true;
	}
	bool setNumber(ParameterId id, Time time, double value) override { return write(id, time, Value(value)); }
	bool getPath(ParameterId id, Time time, PathData& out) override
	{
		Value value;
		if (effect_.params().read(id, time, value)) {
			return false;
		}
		Bytes bytes;
		if (const Bytes* b = value.tryAs<Bytes>()) {
			bytes = *b;
		} else if (const std::string* text = value.tryAs<std::string>(); text == nullptr || !base64Decode(*text, bytes)) {
			return false;
		}
		if (bytes.empty()) {
			out = PathData();
			return true;
		}
		return PathData::decode(bytes, out).ok();
	}
	bool setPath(ParameterId id, Time time, const PathData& value) override
	{
		const ParamDeclaration* d = effect_.params().declaration(id);
		if (d == nullptr) {
			return false;
		}
		return write(id, time, d->type == ParamType::Blob ? Value(value.encode()) : Value(base64Encode(value.encode())));
	}
	bool hostDrawsHandle(ParameterId id) override
	{
		const ParamDeclaration* d = effect_.params().declaration(id);
		return d != nullptr && d->type == ParamType::Double2D && effect_.host().profile().has(Quirk::NativeXYHandles);
	}

private:
	bool write(ParameterId id, Time time, Value value)
	{
		// A drag writes a keyframe only on a parameter that has keyframes, as the host's own
		// controls do.
		const ParamDeclaration* d = effect_.params().declaration(id);
		unsigned keys = 0;
		const bool animated = d != nullptr && effect_.params().keyCount({d->name, id}, keys).ok() && keys > 0;
		return effect_.params().write(id, animated ? std::optional<Time>(time) : std::nullopt, std::move(value)).ok();
	}
	ImageEffect& effect_;
};

}  // namespace

/*! One plug-in record of a native effect. */
class NativeSlot final : public EntrySlot {
public:
	/*! The versions of an effect share its code, so they share `renderLock`. */
	NativeSlot(int index, EffectVersion version, std::shared_ptr<std::recursive_mutex> renderLock)
	: registration_(std::move(version.registration)), make_(std::move(version.make)), logger_(registration_.identifier), renderLock_(std::move(renderLock))
	{
		plugin_.pluginApi = kOfxImageEffectPluginApi;
		plugin_.apiVersion = kOfxImageEffectPluginApiVersion;
		plugin_.pluginIdentifier = registration_.identifier.c_str();
		plugin_.pluginVersionMajor = registration_.major;
		plugin_.pluginVersionMinor = registration_.minor;
		plugin_.setHost = detail::setHostTrampoline(index);
		plugin_.mainEntry = detail::mainEntryTrampoline(index);
		interactEntry_ = detail::interactEntryTrampoline(index);
		customInterpolation_ = detail::customInterpolationTrampoline(index);
	}
	~NativeSlot() override
	{
		if (loaded_) {
			pluginAbandoned();
		}
	}
	NativeSlot(const NativeSlot&) = delete;
	NativeSlot& operator=(const NativeSlot&) = delete;

	OfxPlugin* plugin() noexcept override { return &plugin_; }
	const std::string& identifier() const noexcept override { return registration_.identifier; }
	void setHost(OfxHost* host) noexcept override { host_ = host; }

	OfxStatus mainEntry(const char* action, const void* handle, OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs) noexcept override
	{
		return guarded("Action ", action, [&] { return dispatch(parseAction(action), action, handle, inArgs, outArgs); });
	}
	OfxStatus interactEntry(const char* action, const void* handle, OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs) noexcept override
	{
		return guarded("Overlay action ", action, [&] { return interactDispatch(parseAction(action), handle, inArgs, outArgs); });
	}
	OfxStatus customInterpolation(OfxParamSetHandle paramSet, OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs) noexcept override
	{
		return guarded("Interpolation of ", "a custom parameter", [&] { return interpolate(paramSet, inArgs, outArgs); });
	}

private:
	/*! The one catch boundary of each entry point. */
	template <typename Work>
	OfxStatus guarded(const char* what, const char* action, const Work& work) noexcept
	{
		try {
			try {
				return work();
			} catch (const OfxGripException& e) {
				logger_.error(std::string(what) + (action ? action : "?") + " failed: " + e.error().describe());
				return statusOf(e.error());
			} catch (const std::exception& e) {
				logger_.error(std::string(what) + (action ? action : "?") + " threw: " + e.what());
			} catch (...) {
				logger_.error(std::string(what) + (action ? action : "?") + " threw an unknown exception");
			}
		} catch (...) {
			// The log line itself failed. The status still reports the action's failure.
		}
		return kOfxStatFailed;
	}

	static OfxStatus statusOf(const Error& e) noexcept { return InstanceActions::statusOf(e); }
	OfxStatus finish(const char* what, const Error& e) { return actions_.finish(what, e); }

	PropertySet effectProperties(const void* handle) const
	{
		OfxPropertySetHandle props = nullptr;
		if (handle == nullptr || ImageEffectApiV1(suites_).propertySet(static_cast<OfxImageEffectHandle>(const_cast<void*>(handle)), props)) {
			return {};
		}
		return PropertySet(suites_.property, props);
	}

	ImageEffect* effectFor(const void* handle) const
	{
		const PropertySet props = effectProperties(handle);
		return props.valid() ? static_cast<ImageEffect*>(props.getPointer(kOfxPropInstanceData).value_or(nullptr)) : nullptr;
	}

	OfxStatus dispatch(Action action, const char* name, const void* handle, OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs)
	{
		const PropertySet in(suites_.property, inArgs);
		const PropertySet out(suites_.property, outArgs);
		auto* object = static_cast<OfxImageEffectHandle>(const_cast<void*>(handle));
		switch (action) {
		case Action::Load:
			return load();
		case Action::Unload:
			return unload();
		case Action::Describe:
			return describe(object);
		case Action::DescribeInContext:
			return describeInContext(object, in);
		case Action::CreateInstance:
			return createInstance(object);
		case Action::Dialog:
			// The handle is the pointer of the request, never an effect.
			return detail::runDialog(handle) ? kOfxStatOK : kOfxStatReplyDefault;
		case Action::Unknown:
			// The handle of an unknown action can be anything, so only an instance's own is followed.
			if (name != nullptr && handle != nullptr) {
				if (ImageEffect* effect = effects_.find([&](ImageEffect& e) { return e.host().handle() == object; })) {
					return actions_.hostAction(name, *effect, in, out);
				}
			}
			logger_.debug(std::string("Unknown action: ") + (name ? name : "?"));
			return kOfxStatReplyDefault;
		default:
			break;
		}
		ImageEffect* effect = effectFor(handle);
		if (effect == nullptr) {
			logger_.warning(std::string("Action ") + actionString(action) + " arrived without an instance");
			return kOfxStatErrBadHandle;
		}
		if (action == Action::DestroyInstance) {
			return destroyInstance(effect);
		}
		effect->host().requestPendingSync(action);
		if (action == Action::InstanceChanged) {
			return changed(*effect, in);
		}
		if (action == Action::SyncPrivateData) {
			const HostInstance::PhaseScope scope(Phase::SyncPrivateData);
			followProjectSize(*effect);
		}
		return actions_.dispatch(action, *effect, in, out);
	}

	// ---- the plug-in ------------------------------------------------------------------------------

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
		HostInstance::forgetLastMessage();
		{
			// A description follows the host's profile.
			std::lock_guard<std::mutex> lock(describedMutex_);
			descriptor_.reset();
			described_.clear();
		}
		logger_.info("Loaded " + registration_.identifier + " " + std::to_string(plugin_.pluginVersionMajor) + "." + std::to_string(plugin_.pluginVersionMinor) + " in host\n" + profile_.describe());
		if (registration_.onLoad) {
			registration_.onLoad(profile_, logger_);
		}
		if (!loaded_) {
			pluginLoaded();
		}
		loaded_ = true;
		return kOfxStatOK;
	}

	OfxStatus unload()
	{
		if (loaded_) {
			loaded_ = false;
			if (registration_.onUnload) {
				registration_.onUnload();
			}
			if (pluginUnloaded()) {
				logger_.info("Unload: the binary's last plug-in released the GPU device state");
			}
		}
		return kOfxStatOK;
	}

	void record(const DescribeReport& report)
	{
		for (const std::string& name : report.rejected.names) {
			profile_.extensionPropertyAccepted[name] = false;
			if (name == kOfxParamPropDefaultCoordinateSystem) {
				coordinatesRefused_ = true;
			}
			logger_.debug("The host refused a descriptor property: " + name);
		}
		for (const std::string& warning : report.warnings) {
			logger_.warning(warning);
		}
		for (const std::string& omitted : report.omitted) {
			logger_.warning("Parameter left out: " + omitted);
		}
	}

	/*! An object that only describes. */
	std::unique_ptr<ImageEffect> prototype() const { return made(registration_.describer ? registration_.describer : make_); }

	std::unique_ptr<ImageEffect> made(const EffectMaker& maker) const
	{
		std::unique_ptr<ImageEffect> effect = maker();
		if (!effect) {
			throw OfxGripException(Error::make(ErrorCode::Memory, "The effect object was not made").with("effect", registration_.identifier));
		}
		return effect;
	}

	/*! Has the effect describe itself. The description holds until the next describe action. */
	std::shared_ptr<const EffectDescriptor> describeEffect()
	{
		const auto descriptor = std::make_shared<EffectDescriptor>();
		descriptor->bundlePath = bundlePath_;
		descriptor->log = &logger_;
		prototype()->describe(*descriptor);
		if (descriptor->label.empty() || descriptor->contexts.empty() || descriptor->depths.empty()) {
			throw OfxGripException(Error::make(ErrorCode::InvalidManifest, "An effect needs a label, a context, and a pixel depth").with("effect", registration_.identifier));
		}
		std::lock_guard<std::mutex> lock(describedMutex_);
		descriptor_ = descriptor;
		return descriptor;
	}

	/*! The current description. A host that reads its descriptor cache may create an instance
	    without a describe action. */
	std::shared_ptr<const EffectDescriptor> effectDescription()
	{
		{
			std::lock_guard<std::mutex> lock(describedMutex_);
			if (descriptor_) {
				return descriptor_;
			}
		}
		return describeEffect();
	}

	OfxStatus describe(OfxImageEffectHandle handle)
	{
		if (!loaded_ && load() != kOfxStatOK) {
			// Some hosts describe without a preceding load.
			return kOfxStatErrMissingHostFeature;
		}
		bundlePath_ = pathText(pathFromHostText(effectProperties(handle).getString(kOfxPluginPropFilePath, std::string(), 0)));
		EffectDescriptor descriptor = *describeEffect();
		bool temporal = false;
		for (EffectKind kind : descriptor.contexts) {
			ContextDescriptor context(kind, profile_, ids_, bundlePath_, DescribePurpose::Check);
			prototype()->describeInContext(context);
			if (Error e = context.finish()) {
				return finish("Describe", e.with("context", std::string(toString(kind))));
			}
			temporal = temporal || std::any_of(context.clips().begin(), context.clips().end(), [](const ClipDeclaration& c) { return c.temporalAccess; });
			withdrawUnserved(descriptor, context.takeComponents());
		}
		DescribeReport report;
		const Error e = lowerEffect(descriptor, temporal, profile_, suites_, handle, interactEntry_, report);
		record(report);
		return finish("Describe", e);
	}

	/*! Takes back each GPU API a component's part of a render does not run on. */
	void withdrawUnserved(EffectDescriptor& descriptor, const std::vector<std::unique_ptr<Component>>& components)
	{
		const std::array<std::pair<GpuApi, bool*>, 4> declared{{{GpuApi::Metal, &descriptor.metalRender}, {GpuApi::Cuda, &descriptor.cudaRender}, {GpuApi::OpenCL, &descriptor.openCLRender}, {GpuApi::OpenGL, &descriptor.openGLRender}}};
		for (const auto& [api, on] : declared) {
			const GpuApi each = api;
			if (*on && !std::all_of(components.begin(), components.end(), [each](const auto& component) { return component->rendersOn(each); })) {
				*on = false;
				logger_.info("A component does not run on " + std::string(toString(api)) + ", so the effect declares no " + std::string(toString(api)) + " render");
			}
		}
		descriptor.cudaStream = descriptor.cudaStream && descriptor.cudaRender;
	}

	OfxStatus describeInContext(OfxImageEffectHandle handle, const PropertySet& in)
	{
		const std::shared_ptr<const EffectDescriptor> described = effectDescription();
		const EffectDescriptor& descriptor = *described;
		const std::string stated = in.getString(kOfxImageEffectPropContext, std::string(), 0);
		EffectKind kind = descriptor.contexts.front();
		if (!parseOfxContext(stated, kind) || std::find(descriptor.contexts.begin(), descriptor.contexts.end(), kind) == descriptor.contexts.end()) {
			return finish("Describe-in-context", Error::make(ErrorCode::Unsupported, "The effect does not support the context").with("context", stated));
		}
		ContextDescriptor context(kind, profile_, ids_, bundlePath_, DescribePurpose::Host);
		const std::unique_ptr<ImageEffect> effect = prototype();
		effect->describeInContext(context);
		if (Error e = context.finish()) {
			return finish("Describe-in-context", e);
		}
		{
			std::lock_guard<std::mutex> lock(describedMutex_);
			described_[kind] = {context.clips(), std::make_shared<const std::deque<ParamDeclaration>>(context.params().declarations())};
		}
		context.prepareForHost();
		DescribeReport report;
		const Error e = lowerContext(context, descriptor.label, suites_, handle, customInterpolation_, report);
		record(report);
		return finish("Describe-in-context", e);
	}

	// ---- the instance -----------------------------------------------------------------------------

	OfxStatus createInstance(OfxImageEffectHandle handle)
	{
		std::unique_ptr<ImageEffect> effect = made(make_);
		const HostInstance::PhaseScope scope(Phase::CreateInstance);
		if (Error e = bind(*effect, handle)) {
			return finish("Creating the instance", e);
		}
		const PropertySet props = effectProperties(handle);
		if (Error e = props.setPointer(kOfxPropInstanceData, effect.get())) {
			return finish("Creating the instance", e);
		}
		effects_.add(effect->host().paramSet(), effect.get());
		Error e;
		try {
			e = runCreation(*effect);
		} catch (...) {
			release(*effect, props);
			throw;
		}
		if (e && !e.isCancellation()) {
			// The host sends no destroy action for an instance that failed to create.
			release(*effect, props);
			return finish("Creating the instance", e);
		}
		return finish("Creating the instance", effect.release()->creationStatus());
	}

	Error bind(ImageEffect& effect, OfxImageEffectHandle handle)
	{
		const std::shared_ptr<const EffectDescriptor> described = effectDescription();
		const EffectDescriptor& descriptor = *described;
		effect.instance_ = std::make_unique<ImageEffect::Instance>(suites_, profile_, registration_.identifier, logger_, handle);
		ImageEffect::Instance& self = *effect.instance_;
		self.host.effectLock().configure(descriptor.threadSafety, renderLock_);
		const PropertySet props = self.host.properties();
		self.context = descriptor.contexts.front();
		EffectKind stated{};
		if (parseOfxContext(props.getString(kOfxImageEffectPropContext, std::string(), 0), stated) && std::find(descriptor.contexts.begin(), descriptor.contexts.end(), stated) != descriptor.contexts.end()) {
			self.context = stated;
		}
		self.host.setEffectLabel(descriptor.label);
		self.bundlePath = bundlePath_;
		self.colourManagement = descriptor.colourManagement;
		self.depths = descriptor.depths;
		self.generatedDepth = generatedDepth(descriptor, profile_);
		self.temporalAccess = descriptor.temporalAccess;
		self.frameVarying = descriptor.frameVarying;
		self.multiPlanar = profile_.capabilities.multiPlanar && std::any_of(descriptor.extensionProperties.begin(), descriptor.extensionProperties.end(), [](const ExtensionProperty& p) { return p.name == nuke::kPropMultiPlanar; });

		ContextDescriptor context(self.context, profile_, ids_, bundlePath_);
		Described told;
		{
			std::lock_guard<std::mutex> lock(describedMutex_);
			if (const auto it = described_.find(self.context); it != described_.end()) {
				told = it->second;
			}
		}
		context.setDescribed(told.params);
		effect.describeInContext(context);
		if (Error e = context.finish()) {
			return e;
		}
		// A host that reads its descriptor cache may create an instance without a description.
		if (told.params != nullptr && (told.clips != context.clips() || *told.params != context.params().declarations())) {
			return Error::make(ErrorCode::InvalidManifest, "The instance declares other clips or parameters than the description").with("context", std::string(toString(self.context)));
		}
		self.clips = context.clips();
		self.clipNames = context.clipNames();
		self.components = context.takeComponents();
		std::stable_sort(self.components.begin(), self.components.end(), [](const auto& a, const auto& b) { return a->priority() < b->priority(); });

		if (Error e = self.host.bindParameterSet()) {
			return e;
		}
		self.host.setResolvePage(readCreateInstanceArgs(props).resolvePage);
		self.host.bindContextParameter(self.context);
		self.host.bindClips(self.clipNames);
		self.host.bindState();
		self.params = std::make_unique<ParamSet>(self.host, context.params().declarations());
		self.access = std::make_unique<ParamAccess>(*self.params);
		if (descriptor.sequentialRender != SequentialRender::No) {
			// Q-RESOLVE-013: some hosts have the property on the instance only.
			props.trySetInt(kOfxImageEffectInstancePropSequentialRender, static_cast<int>(descriptor.sequentialRender));
		}
		return Error::none();
	}

	/*! Q-RESOLVE-005: a host without the coordinate-system property takes a normalized default as
	    pixels. The first creation converts it, and the saved state names what was converted. An
	    instance created at a reduced playback resolution sees a small project first
	    (Q-RESOLVE-041), so a converted value that nobody changed follows a project that grows.
	    Reads follow at once, and the host's value at the next action that may write. */
	Error placeDefaults(ImageEffect& effect)
	{
		if (!profile_.has(Quirk::NoDefaultCoordinateSystem) && !coordinatesRefused_.load()) {
			return Error::none();
		}
		PlacedDefaults placed;
		if (Bytes data; effect.host().state().load(kPlacedDefaultsKey, data).ok()) {
			placed = decodePlacedDefaults(data);
		}
		bool changed = false;
		if (Error e = effect.params().placeDefaults(placed, changed)) {
			return e;
		}
		return changed ? effect.host().state().store(kPlacedDefaultsKey, encodePlacedDefaults(placed)) : Error::none();
	}

	/*! Leaves a converted default alone from now on, because the user set the parameter. The user
	    can type the converted value itself. */
	void keepEdited(ImageEffect& effect, const std::string& name)
	{
		const ParamDeclaration* declaration = effect.params().declaration(std::string_view(name));
		if (declaration == nullptr || effect.host().isWriting(declaration->id)) {
			return;
		}
		Bytes data;
		if (effect.host().state().load(kPlacedDefaultsKey, data)) {
			return;
		}
		PlacedDefaults placed = decodePlacedDefaults(data);
		const auto entry = placed.find(name);
		if (entry == placed.end() || entry->second.values.empty()) {
			return;
		}
		entry->second.values.clear();
		if (Error e = effect.host().state().store(kPlacedDefaultsKey, encodePlacedDefaults(placed))) {
			logger_.warning("An edited position was not marked as the user's: " + e.describe());
		}
	}

	void followProjectSize(ImageEffect& effect)
	{
		if (Error e = placeDefaults(effect)) {
			logger_.warning("A default was not moved to the project's full size: " + e.describe());
		}
	}

	Error runCreation(ImageEffect& effect)
	{
		if (Error e = placeDefaults(effect)) {
			return e;
		}
		return actions_.create(effect);
	}

	/*! Ends the host's ways to reach the object, and its components, which may use the members of
	    its class. */
	void release(ImageEffect& effect, const PropertySet& props)
	{
		detail::dropDialogs(effect);
		if (props.valid()) {
			props.setPointer(kOfxPropInstanceData, nullptr);
		}
		effects_.remove(&effect);
		{
			const std::lock_guard<std::mutex> lock(overlaysMutex_);
			std::erase_if(overlays_, [&effect](const auto& entry) { return entry.second == &effect; });
		}
		effect.instance_->components.clear();
	}

	OfxStatus destroyInstance(ImageEffect* effect)
	{
		const std::unique_ptr<ImageEffect> owned(effect);
		const HostInstance::PhaseScope scope(Phase::Destroy);
		InstanceActions::destroy(*effect);
		release(*effect, effect->host().properties());
		return kOfxStatOK;
	}

	OfxStatus changed(ImageEffect& effect, const PropertySet& in)
	{
		const InstanceChangedArgs args = readInstanceChangedArgs(in);
		if (!args.isClip) {
			const ParamDeclaration* declaration = effect.params().declaration(std::string_view(args.name));
			if (declaration == nullptr) {
				// Q-RESOLVE-035: hosts report names the plug-in never declared.
				return kOfxStatOK;
			}
			if (args.reason == ChangeReason::PluginEdited && effect.host().isWriting(declaration->id)) {
				// Q-RESOLVE-039: the report of the plug-in's own write.
				return kOfxStatOK;
			}
		}
		const HostInstance::PhaseScope scope(Phase::InstanceChanged);
		if (!args.isClip && args.reason == ChangeReason::UserEdited) {
			keepEdited(effect, args.name);
		}
		followProjectSize(effect);
		const OfxStatus status = actions_.changed(effect, args);
		if (!args.isClip && args.reason != ChangeReason::TimeChanged) {
			redrawOverlays(effect);
		}
		return status;
	}

	// ---- the entries beside the actions -------------------------------------------------------------

	OfxStatus interpolate(OfxParamSetHandle paramSet, OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs)
	{
		const PropertySet in(suites_.property, inArgs);
		const PropertySet out(suites_.property, outArgs);
		if (!in.valid() || !out.valid()) {
			return kOfxStatErrBadHandle;
		}
		const std::string name = in.getString(kOfxPropName, std::string(), 0);
		const std::string left = in.getString(kOfxParamPropCustomValue, std::string(), 0);
		const std::string right = in.getString(kOfxParamPropCustomValue, std::string(), 1);
		const double amount = in.getDouble(kOfxParamPropInterpolationAmount, 0.0, 0);
		std::string value;
		{
			const LiveInstances<ImageEffect>::Use live(effects_, paramSet);
			const ParamDeclaration* d = live.effect() == nullptr ? nullptr : live.effect()->params().declaration(std::string_view(name));
			value = d != nullptr ? live.effect()->interpolateCustom(*d, left, right, amount, in.getDouble(kOfxPropTime, 0.0, 0)) : interpolateCustomText(left, right, amount);
		}
		return statusOf(out.setString(kOfxParamPropCustomValue, value));
	}

	// ---- the overlay ------------------------------------------------------------------------------

	class Owner final : public OverlayOwner {
	public:
		explicit Owner(ImageEffect& effect) : effect_(effect), parameters_(effect) {}
		HostInstance& host() override { return effect_.host(); }
		std::unique_ptr<OverlayControl> createOverlay() override
		{
			std::unique_ptr<OverlayControl> control = effect_.createOverlay(parameters_);
			for (const std::unique_ptr<Component>& component : effect_.instance_->components) {
				if (!control) {
					control = component->createOverlay(effect_, parameters_);
				}
			}
			return control;
		}
		void flush() override { InstanceActions::flush(effect_); }

	private:
		ImageEffect& effect_;
		NativeOverlayParameters parameters_;
	};

	/*! Asks the host to redraw the overlays of an instance. A host draws them with the image, so a change
	    that renders nothing would otherwise show only at the next redraw (Q-RESOLVE-057). */
	void redrawOverlays(const ImageEffect& effect)
	{
		std::vector<OfxInteractHandle> handles;
		{
			const std::lock_guard<std::mutex> lock(overlaysMutex_);
			for (const auto& [handle, owner] : overlays_) {
				if (owner == &effect) {
					handles.push_back(handle);
				}
			}
		}
		for (OfxInteractHandle handle : handles) {
			// A host without the function redraws in its own time.
			static_cast<void>(InteractApiV1(suites_).redraw(handle));
		}
	}

	OfxStatus interactDispatch(Action action, const void* handle, OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs)
	{
		OfxPropertySetHandle set = nullptr;
		if (handle != nullptr) {
			InteractApiV1(suites_).propertySet(static_cast<OfxInteractHandle>(const_cast<void*>(handle)), set);
		}
		const PropertySet props(suites_.property, set);
		if (action == Action::Describe) {
			if (props.valid()) {
				props.trySetInt(kOfxInteractPropHasAlpha, 0);
				props.trySetInt(kOfxInteractPropBitDepth, 8);
			}
			return kOfxStatOK;
		}
		if (!props.valid()) {
			return kOfxStatErrBadHandle;
		}
		if (action == Action::CreateInstance) {
			ImageEffect* effect = effectFor(props.getPointer(kOfxPropEffectInstance).value_or(nullptr));
			if (effect == nullptr) {
				logger_.warning("An overlay was created for an unknown instance");
				return kOfxStatErrBadHandle;
			}
			auto interact = std::make_unique<OverlayInteract>(std::make_unique<Owner>(*effect), const_cast<void*>(handle));
			if (!interact->hasControl()) {
				return kOfxStatOK;
			}
			if (Error e = props.setPointer(kOfxPropInstanceData, interact.get())) {
				return finish("Creating the overlay", e);
			}
			interact.release();
			const std::lock_guard<std::mutex> lock(overlaysMutex_);
			overlays_[static_cast<OfxInteractHandle>(const_cast<void*>(handle))] = effect;
			return kOfxStatOK;
		}
		auto* interact = static_cast<OverlayInteract*>(props.getPointer(kOfxPropInstanceData).value_or(nullptr));
		if (action == Action::DestroyInstance) {
			{
				const std::lock_guard<std::mutex> lock(overlaysMutex_);
				overlays_.erase(static_cast<OfxInteractHandle>(const_cast<void*>(handle)));
			}
			props.setPointer(kOfxPropInstanceData, nullptr);
			delete interact;
			return kOfxStatOK;
		}
		return interact == nullptr ? kOfxStatReplyDefault : interact->dispatch(action, PropertySet(suites_.property, inArgs), PropertySet(suites_.property, outArgs));
	}

	/*! What the host was told about a context. */
	struct Described {
		std::deque<ClipDeclaration> clips;
		std::shared_ptr<const std::deque<ParamDeclaration>> params;
	};

	const EffectRegistration registration_;
	EffectMaker make_;
	FileLogger logger_;
	const std::shared_ptr<std::recursive_mutex> renderLock_;
	InstanceActions actions_{logger_};
	OfxPlugin plugin_{};
	OfxPluginEntryPoint* interactEntry_{nullptr};
	OfxCustomParamInterpFuncV1* customInterpolation_{nullptr};
	OfxHost* host_{nullptr};
	Suites suites_;
	HostProfile profile_;
	ParameterIds ids_;
	bool loaded_{false};
	std::string bundlePath_;
	std::mutex describedMutex_;
	std::shared_ptr<const EffectDescriptor> descriptor_;
	std::map<EffectKind, Described> described_;
	std::atomic<bool> coordinatesRefused_{false};
	LiveInstances<ImageEffect> effects_;
	std::mutex overlaysMutex_;
	/*! The overlays the host shows, with their effects. */
	std::map<OfxInteractHandle, const ImageEffect*> overlays_;
};

int registerEffect(EffectRegistration registration, EffectMaker make)
{
	if (registration.identifier.empty() || !make) {
		return -1;
	}
	std::vector<unsigned> majors{registration.major};
	for (unsigned major : registration.deprecatedMajors) {
		if (major < registration.major && std::find(majors.begin(), majors.end(), major) == majors.end()) {
			majors.push_back(major);
		}
	}
	std::vector<EffectVersion> versions;
	for (const unsigned major : majors) {
		EffectVersion& version = versions.emplace_back(EffectVersion{registration, make});
		version.registration.major = major;
	}
	return registerEffectVersions(std::move(versions));
}

int registerEffectVersions(std::vector<EffectVersion> versions)
{
	if (versions.empty() || versions.front().registration.identifier.empty() || std::any_of(versions.begin(), versions.end(), [](const EffectVersion& version) { return !version.make; })) {
		return -1;
	}
	const std::string identifier = versions.front().registration.identifier;
	const auto renderLock = std::make_shared<std::recursive_mutex>();
	return PluginRegistry::instance().add(identifier, versions.size(), [&](int index, std::size_t ordinal) { return std::make_unique<NativeSlot>(index, std::move(versions[ordinal]), renderLock); });
}

OFXGRIP_NAMESPACE_END
