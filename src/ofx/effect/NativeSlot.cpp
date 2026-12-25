// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/Registration.hpp>

#include "BinaryState.hpp"
#include "EffectInstance.hpp"
#include "LiveInstances.hpp"

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/CustomInterpolation.hpp>
#include <ofxgrip/core/Plist.hpp>
#include <ofxgrip/ofx/RenderWatermark.hpp>
#include <ofxgrip/ofx/api/HostProbe.hpp>
#include <ofxgrip/ofx/api/SuiteApi.hpp>
#include <ofxgrip/ofx/effect/DialogRequest.hpp>
#include <ofxgrip/ofx/effect/FileLogger.hpp>
#include <ofxgrip/ofx/effect/FrameImages.hpp>
#include <ofxgrip/ofx/effect/Lowering.hpp>
#include <ofxgrip/ofx/effect/OverlayInteract.hpp>
#include <ofxgrip/ofx/effect/Replies.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <exception>
#include <map>
#include <mutex>

OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! The blob of the normalized defaults that were converted to pixels (Q-RESOLVE-005). */
constexpr const char* kPlacedDefaultsKey = "ofxgrip.placedDefaults";

/*! A normalized default the framework converted. `values` is empty when the value came from a
    project, which the framework leaves alone. */
struct PlacedDefault {
	Point2D size;
	std::vector<double> values;
};
using PlacedDefaults = std::map<std::string, PlacedDefault>;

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

/*! Equal within what a host's text or single-precision store changes. */
bool sameNumbers(const std::vector<double>& a, const std::vector<double>& b)
{
	return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](double x, double y) { return std::abs(x - y) <= 1e-6 * std::max({1.0, std::abs(x), std::abs(y)}); });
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
	NativeSlot(int index, std::shared_ptr<const EffectRegistration> registration, EffectMaker make, unsigned major)
	: registration_(std::move(registration)), make_(std::move(make)), logger_(registration_->identifier)
	{
		plugin_.pluginApi = kOfxImageEffectPluginApi;
		plugin_.apiVersion = kOfxImageEffectPluginApiVersion;
		plugin_.pluginIdentifier = registration_->identifier.c_str();
		plugin_.pluginVersionMajor = major;
		plugin_.pluginVersionMinor = registration_->minor;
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
	const std::string& identifier() const noexcept override { return registration_->identifier; }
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

	static OfxStatus statusOf(const Error& e) noexcept { return e.ok() || e.isCancellation() ? kOfxStatOK : errorToStatus(e); }

	/*! Logs a failed hook and gives its status. */
	OfxStatus finish(const char* what, const Error& e)
	{
		if (e && !e.isCancellation()) {
			logger_.error(std::string(what) + " failed: " + e.describe());
		}
		return statusOf(e);
	}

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
		return dispatchToInstance(action, *effect, in, out);
	}

	OfxStatus dispatchToInstance(Action action, ImageEffect& effect, const PropertySet& in, const PropertySet& out)
	{
		using Scope = HostInstance::PhaseScope;
		switch (action) {
		case Action::InstanceChanged:
			return changed(effect, in);
		case Action::BeginInstanceChanged:
		case Action::EndInstanceChanged: {
			if (effect.host().isWriting()) {
				// Q-RESOLVE-039: the bracket around the report of the plug-in's own write.
				return kOfxStatOK;
			}
			const Scope scope(Phase::InstanceChanged);
			const Error e = action == Action::BeginInstanceChanged ? effect.changesBegan() : effect.changesEnded();
			return finish("The change", e ? e : effect.host().state().commit());
		}
		case Action::BeginInstanceEdit:
			return finish("Opening the controls", effect.editBegan());
		case Action::EndInstanceEdit:
			return finish("Closing the controls", effect.editEnded());
		case Action::SyncPrivateData:
			return sync(effect);
		case Action::PurgeCaches:
			for (const std::unique_ptr<Component>& component : effect.instance_->components) {
				component->purgeCaches(effect);
			}
			effect.purgeCaches();
			return kOfxStatOK;
		case Action::GetRegionOfDefinition:
			return regionOfDefinition(effect, in, out);
		case Action::GetRegionsOfInterest:
			return regionsOfInterest(effect, in, out);
		case Action::GetTimeDomain: {
			const Scope scope(Phase::Geometry);
			const std::optional<FrameRange> range = effect.timeDomain();
			return range ? finish("The time domain", writeTimeDomain(*range, out)) : kOfxStatReplyDefault;
		}
		case Action::GetFramesNeeded:
			return framesNeeded(effect, in, out);
		case Action::GetClipPreferences: {
			const Scope scope(Phase::ClipPreferences);
			std::optional<ClipPreferences> answer = effect.clipPreferences();
			for (const std::unique_ptr<Component>& component : effect.instance_->components) {
				component->clipPreferences(effect, answer);
			}
			if (!answer) {
				return kOfxStatReplyDefault;
			}
			writeClipPreferences(*answer, out);
			return kOfxStatOK;
		}
		case Action::GetOutputColourspace: {
			const Scope scope(Phase::ClipPreferences);
			const std::optional<std::string> name = effect.outputColourspace(in.getStrings(kOfxImageClipPropPreferredColourspaces));
			return name ? finish("The output colourspace", writeOutputColourspace(*name, out)) : kOfxStatReplyDefault;
		}
		case Action::IsIdentity:
			return identity(effect, in, out);
		case Action::BeginSequenceRender:
		case Action::EndSequenceRender: {
			const Scope scope(Phase::Render);
			SequenceRenderArgs args = readSequenceRenderArgs(in);
			args.renderScale = toEffectScale(args.renderScale, effect.host().canonicalScale());
			return finish("The sequence", action == Action::BeginSequenceRender ? effect.sequenceBegan(args) : effect.sequenceEnded(args));
		}
		case Action::Render:
			return render(effect, in);
		case Action::OpenGLContextAttached:
		case Action::OpenGLContextDetached: {
			const Scope scope(Phase::Render);
			return finish("The OpenGL context", action == Action::OpenGLContextAttached ? effect.openGLAttached() : effect.openGLDetached());
		}
		default:
			return kOfxStatReplyDefault;
		}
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
		logger_.info("Loaded " + registration_->identifier + " " + std::to_string(plugin_.pluginVersionMajor) + "." + std::to_string(plugin_.pluginVersionMinor) + " in host\n" + profile_.describe());
		if (registration_->onLoad) {
			registration_->onLoad(profile_, logger_);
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
			if (registration_->onUnload) {
				registration_->onUnload();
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
	std::unique_ptr<ImageEffect> prototype() const
	{
		std::unique_ptr<ImageEffect> effect = make_();
		if (!effect) {
			throw OfxGripException(Error::make(ErrorCode::Memory, "The effect object was not made").with("effect", registration_->identifier));
		}
		return effect;
	}

	/*! The effect's own description. */
	Error describedEffect(ImageEffect& effect, EffectDescriptor& descriptor) const
	{
		effect.describe(descriptor);
		if (descriptor.label.empty() || descriptor.contexts.empty() || descriptor.depths.empty()) {
			return Error::make(ErrorCode::InvalidManifest, "An effect needs a label, a context, and a pixel depth").with("effect", registration_->identifier);
		}
		return Error::none();
	}

	OfxStatus describe(OfxImageEffectHandle handle)
	{
		if (!loaded_ && load() != kOfxStatOK) {
			// Some hosts describe without a preceding load.
			return kOfxStatErrMissingHostFeature;
		}
		const std::unique_ptr<ImageEffect> effect = prototype();
		EffectDescriptor descriptor;
		if (Error e = describedEffect(*effect, descriptor)) {
			return finish("Describe", e);
		}
		bool temporal = false;
		for (EffectKind kind : descriptor.contexts) {
			ContextDescriptor context(kind, profile_, ids_);
			prototype()->describeInContext(context);
			if (Error e = context.finish()) {
				return finish("Describe", e.with("context", std::string(toString(kind))));
			}
			temporal = temporal || std::any_of(context.clips().begin(), context.clips().end(), [](const ClipDeclaration& c) { return c.temporalAccess; });
		}
		bundlePath_ = effectProperties(handle).getString(kOfxPluginPropFilePath, std::string(), 0);
		DescribeReport report;
		const Error e = lowerEffect(descriptor, temporal, profile_, suites_, handle, interactEntry_, report);
		record(report);
		return finish("Describe", e);
	}

	OfxStatus describeInContext(OfxImageEffectHandle handle, const PropertySet& in)
	{
		const std::unique_ptr<ImageEffect> effect = prototype();
		EffectDescriptor descriptor;
		if (Error e = describedEffect(*effect, descriptor)) {
			return finish("Describe-in-context", e);
		}
		const std::string stated = in.getString(kOfxImageEffectPropContext, std::string(), 0);
		EffectKind kind = descriptor.contexts.front();
		if (!parseOfxContext(stated, kind) || std::find(descriptor.contexts.begin(), descriptor.contexts.end(), kind) == descriptor.contexts.end()) {
			return finish("Describe-in-context", Error::make(ErrorCode::Unsupported, "The effect does not support the context").with("context", stated));
		}
		ContextDescriptor context(kind, profile_, ids_);
		effect->describeInContext(context);
		if (Error e = context.finish()) {
			return finish("Describe-in-context", e);
		}
		{
			std::lock_guard<std::mutex> lock(describedMutex_);
			described_[kind] = {context.clips(), context.params().declarations()};
		}
		DescribeReport report;
		const Error e = lowerContext(context, descriptor.label, suites_, handle, customInterpolation_, report);
		record(report);
		return finish("Describe-in-context", e);
	}

	// ---- the instance -----------------------------------------------------------------------------

	OfxStatus createInstance(OfxImageEffectHandle handle)
	{
		std::unique_ptr<ImageEffect> effect = prototype();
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
		effect.release();
		return kOfxStatOK;
	}

	Error bind(ImageEffect& effect, OfxImageEffectHandle handle)
	{
		EffectDescriptor descriptor;
		if (Error e = describedEffect(effect, descriptor)) {
			return e;
		}
		effect.instance_ = std::make_unique<ImageEffect::Instance>(suites_, profile_, registration_->identifier, logger_, handle);
		ImageEffect::Instance& self = *effect.instance_;
		const PropertySet props = self.host.properties();
		self.context = descriptor.contexts.front();
		EffectKind stated{};
		if (parseOfxContext(props.getString(kOfxImageEffectPropContext, std::string(), 0), stated) && std::find(descriptor.contexts.begin(), descriptor.contexts.end(), stated) != descriptor.contexts.end()) {
			self.context = stated;
		}
		self.bundlePath = bundlePath_;
		self.colourManagement = descriptor.colourManagement;
		self.depths = descriptor.depths;
		self.temporalAccess = descriptor.temporalAccess;

		ContextDescriptor context(self.context, profile_, ids_);
		effect.describeInContext(context);
		if (Error e = context.finish()) {
			return e;
		}
		{
			// A host that reads its descriptor cache may create an instance without a description.
			std::lock_guard<std::mutex> lock(describedMutex_);
			const auto it = described_.find(self.context);
			if (it != described_.end() && it->second != Described{context.clips(), context.params().declarations()}) {
				return Error::make(ErrorCode::InvalidManifest, "The instance declares other clips or parameters than the description").with("context", std::string(toString(self.context)));
			}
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
		if (descriptor.sequentialRender != SequentialRender::No) {
			// Q-RESOLVE-013: some hosts have the property on the instance only.
			props.trySetInt(kOfxImageEffectInstancePropSequentialRender, static_cast<int>(descriptor.sequentialRender));
		}
		return Error::none();
	}

	/*! A normalized default in pixels of the project. */
	static std::vector<double> placedValues(const ParamDeclaration& d, std::vector<double> v, Point2D size, Point2D offset)
	{
		const bool absolute = d.doubleType == DoubleType::XAbsolute || d.doubleType == DoubleType::YAbsolute || d.doubleType == DoubleType::XYAbsolute;
		const bool vertical = d.doubleType == DoubleType::Y || d.doubleType == DoubleType::YAbsolute;
		const Point2D origin = absolute ? offset : Point2D{};
		if (d.type == ParamType::Double) {
			v[0] = vertical ? v[0] * size.y + origin.y : v[0] * size.x + origin.x;
		} else {
			v[0] = v[0] * size.x + origin.x;
			v[1] = v[1] * size.y + origin.y;
		}
		return v;
	}

	/*! Q-RESOLVE-005: a host without the coordinate-system property takes a normalized default as
	    pixels. The first creation converts it, and the saved state names what was converted. An
	    instance created at a reduced playback resolution sees a small project first
	    (Q-RESOLVE-041), so a converted value that nobody changed follows a project that grows. */
	Error placeDefaults(ImageEffect& effect)
	{
		if (!profile_.has(Quirk::NoDefaultCoordinateSystem) && !coordinatesRefused_.load()) {
			return Error::none();
		}
		const Point2D size = effect.host().time().projectSize();
		const Point2D offset = effect.host().time().projectOffset();
		if (!(size.x > 0.0 && size.y > 0.0)) {
			return Error::none();
		}
		PlacedDefaults placed;
		if (Bytes data; effect.host().state().load(kPlacedDefaultsKey, data).ok()) {
			placed = decodePlacedDefaults(data);
		}
		bool stored = false;
		for (const ParamDeclaration* d : effect.params().declarations()) {
			if (d->defaultCoordinates != CoordinateSystem::Normalised) {
				continue;
			}
			const auto known = placed.find(d->name);
			if (known != placed.end() && (known->second.values.empty() || !(size.x > known->second.size.x && size.y > known->second.size.y))) {
				continue;
			}
			std::vector<double> fractions = detail::valueNumbers(d->defaultValue);
			fractions.resize(static_cast<std::size_t>(paramDimensions(d->type)), 0.0);
			Value current;
			unsigned keys = 0;
			if (effect.params().read(d->id, std::nullopt, current)) {
				continue;
			}
			effect.params().keyCount({d->name, d->id}, keys);
			PlacedDefault entry{size, {}};
			if (keys == 0 && sameNumbers(detail::valueNumbers(current), known == placed.end() ? fractions : known->second.values)) {
				entry.values = placedValues(*d, fractions, size, offset);
				const std::vector<double>& v = entry.values;
				Value value = v.size() == 1 ? Value(v[0]) : v.size() == 2 ? Value(Point2D{v[0], v[1]}) : Value(Point3D{v[0], v[1], v[2]});
				if (Error e = effect.params().write(d->id, std::nullopt, std::move(value))) {
					return e;
				}
			}
			placed[d->name] = std::move(entry);
			stored = true;
		}
		return stored ? effect.host().state().store(kPlacedDefaultsKey, encodePlacedDefaults(placed)) : Error::none();
	}

	void followProjectSize(ImageEffect& effect)
	{
		if (Error e = placeDefaults(effect)) {
			logger_.warning("A default was not moved to the project's full size: " + e.describe());
		}
	}

	Error runCreation(ImageEffect& effect)
	{
		ImageEffect::Instance& self = *effect.instance_;
		if (Error e = placeDefaults(effect)) {
			return e;
		}
		// The components that were created are destroyed when a later step fails.
		struct Rollback {
			ImageEffect& effect;
			std::size_t created{0};
			~Rollback()
			{
				while (created > 0) {
					effect.instance_->components[--created]->destroyed(effect);
				}
			}
		} rollback{effect};
		for (const std::unique_ptr<Component>& component : self.components) {
			if (Error e = component->created(effect); e && !e.isCancellation()) {
				return e;
			}
			++rollback.created;
		}
		if (Error e = effect.created(); e && !e.isCancellation()) {
			return e;
		}
		rollback.created = 0;
		// Q-RESOLVE-041: the size the instance starts with enters the state while writes are
		// allowed. The call stores it.
		self.host.canonicalScale();
		if (Error e = self.host.state().commit()) {
			logger_.warning("The instance state was not saved: " + e.describe());
		}
		return Error::none();
	}

	/*! Ends the host's ways to reach the object. */
	void release(ImageEffect& effect, const PropertySet& props)
	{
		detail::dropDialogs(effect);
		if (props.valid()) {
			props.setPointer(kOfxPropInstanceData, nullptr);
		}
		effects_.remove(&effect);
	}

	OfxStatus destroyInstance(ImageEffect* effect)
	{
		const std::unique_ptr<ImageEffect> owned(effect);
		const HostInstance::PhaseScope scope(Phase::Destroy);
		effect->destroyed();
		auto& components = effect->instance_->components;
		for (auto it = components.rbegin(); it != components.rend(); ++it) {
			(*it)->destroyed(*effect);
		}
		release(*effect, effect->host().properties());
		return kOfxStatOK;
	}

	OfxStatus changed(ImageEffect& effect, const PropertySet& in)
	{
		InstanceChangedArgs args = readInstanceChangedArgs(in);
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
		args.renderScale = toEffectScale(args.renderScale, effect.host().canonicalScale());
		followProjectSize(effect);
		Error e;
		for (const std::unique_ptr<Component>& component : effect.instance_->components) {
			if (!e) {
				e = component->changed(effect, args);
			}
		}
		if (!e) {
			e = effect.changed(args);
		}
		const Error saved = effect.host().state().commit();
		return finish("The change", e ? e : saved);
	}

	OfxStatus sync(ImageEffect& effect)
	{
		const HostInstance::PhaseScope scope(Phase::SyncPrivateData);
		followProjectSize(effect);
		// The host may not ask again before it saves, so the state is committed whatever fails.
		Error e;
		for (const std::unique_ptr<Component>& component : effect.instance_->components) {
			const Error failed = component->syncPrivateData(effect);
			e = e ? e : failed;
		}
		const Error failed = effect.syncPrivateData();
		e = e ? e : failed;
		const Error saved = effect.host().state().commit();
		return finish("The sync", e ? e : saved);
	}

	// ---- questions --------------------------------------------------------------------------------

	OfxStatus regionOfDefinition(ImageEffect& effect, const PropertySet& in, const PropertySet& out)
	{
		const HostInstance::PhaseScope scope(Phase::Geometry);
		RegionArgs args = readRegionArgs(in, false);
		const double k = effect.host().canonicalScale();
		args.renderScale = toEffectScale(args.renderScale, k);
		const RenderSnapshot snapshot = effect.snapshotAt({.time = args.time, .renderScale = args.renderScale});
		std::optional<RectD> answer = effect.regionOfDefinition(args, snapshot);
		for (const std::unique_ptr<Component>& component : effect.instance_->components) {
			component->regionOfDefinition(effect, args, snapshot, answer);
		}
		return answer ? finish("The region of definition", writeRegionOfDefinition(*answer, k, out)) : kOfxStatReplyDefault;
	}

	OfxStatus regionsOfInterest(ImageEffect& effect, const PropertySet& in, const PropertySet& out)
	{
		const HostInstance::PhaseScope scope(Phase::Geometry);
		RegionArgs args = readRegionArgs(in, true);
		const double k = effect.host().canonicalScale();
		args.renderScale = toEffectScale(args.renderScale, k);
		RectD& roi = args.regionOfInterest;
		roi = {roi.x1 * k, roi.y1 * k, roi.x2 * k, roi.y2 * k};
		const RenderSnapshot snapshot = effect.snapshotAt({.time = args.time, .renderScale = args.renderScale});
		std::optional<ClipRegions> answer = effect.regionsOfInterest(args, snapshot);
		for (const std::unique_ptr<Component>& component : effect.instance_->components) {
			component->regionsOfInterest(effect, args, snapshot, answer);
		}
		if (!answer) {
			return kOfxStatReplyDefault;
		}
		writeRegionsOfInterest(*answer, k, out);
		return kOfxStatOK;
	}

	OfxStatus framesNeeded(ImageEffect& effect, const PropertySet& in, const PropertySet& out)
	{
		const HostInstance::PhaseScope scope(Phase::Geometry);
		const Time time = in.getDouble(kOfxPropTime, 0.0, 0);
		const RenderSnapshot snapshot = effect.snapshotAt({.time = time, .renderScale = toEffectScale({1, 1}, effect.host().canonicalScale())});
		std::optional<ClipFrames> answer = effect.framesNeeded(time, snapshot);
		if (const std::optional<Time> source = snapshot.info().sourceTime; !answer && source) {
			// The host's default is the output time, which a retimer does not read.
			answer = ClipFrames{{kClipSource, {{std::floor(*source), std::ceil(*source)}}}};
		}
		for (const std::unique_ptr<Component>& component : effect.instance_->components) {
			component->framesNeeded(effect, time, snapshot, answer);
		}
		if (!answer) {
			return kOfxStatReplyDefault;
		}
		writeFramesNeeded(effect.host(), *answer, out);
		return kOfxStatOK;
	}

	OfxStatus identity(ImageEffect& effect, const PropertySet& in, const PropertySet& out)
	{
		const HostInstance::PhaseScope scope(Phase::Geometry);
		IsIdentityArgs args = readIsIdentityArgs(in);
		args.renderScale = toEffectScale(args.renderScale, effect.host().canonicalScale());
		const RenderSnapshot snapshot = effect.snapshotAt({.time = args.time, .renderScale = args.renderScale, .field = args.field, .window = args.renderWindow});
		std::optional<Identical> answer = effect.identity(args, snapshot);
		for (const std::unique_ptr<Component>& component : effect.instance_->components) {
			component->identity(effect, args, snapshot, answer);
		}
		if (!answer) {
			return kOfxStatReplyDefault;
		}
		// A retimer that passes its source through shows the frame the host names.
		const Time time = answer->time.value_or(snapshot.info().sourceTime.value_or(args.time));
		writeIdentity(answer->clip, time, effect.instance_->clipNames, out);
		return kOfxStatOK;
	}

	OfxStatus render(ImageEffect& effect, const PropertySet& in)
	{
		const HostInstance::PhaseScope scope(Phase::Render);
		HostInstance& host = effect.host();
		RenderArgs args = readRenderArgs(in);
		args.renderScale = toEffectScale(args.renderScale, host.canonicalScale());
		const RenderSnapshot snapshot = effect.snapshotAt({args.time, args.renderScale, args.field, args.renderWindow, args.draft, args.interactive, args.sequentialStatus});

		FrameImages images(host, args);
		RenderFrame frame(snapshot, args, host.threading(), host.feedback());
		if (!args.openGLEnabled) {
			if (Error e = images.fetchOutput(frame, effect.instance_->depths)) {
				return finish("Render", e);
			}
			std::vector<FrameInput> inputs;
			for (const ClipDeclaration& clip : effect.clips()) {
				inputs.push_back({clip.name, clip.temporalAccess || effect.instance_->temporalAccess});
			}
			images.fetchInputs(frame, inputs);
		}
		if (Error e = effect.render(frame)) {
			return finish("Render", e);
		}
		for (const std::unique_ptr<Component>& component : effect.instance_->components) {
			if (Error e = component->rendered(effect, frame)) {
				return finish("Render", e);
			}
		}
		for (const std::unique_ptr<Component>& component : effect.instance_->components) {
			const std::optional<WatermarkConfiguration> mark = component->watermark(effect, snapshot);
			if (!mark) {
				continue;
			}
			if (args.openGLEnabled) {
				return finish("The watermark", Error::make(ErrorCode::Unsupported, "An OpenGL render has no output image to mark"));
			}
			if (Error e = applyRenderWatermark(frame, *mark)) {
				return finish("The watermark", e);
			}
		}
		return kOfxStatOK;
	}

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
		void flush() override { effect_.host().state().commit(); }

	private:
		ImageEffect& effect_;
		NativeOverlayParameters parameters_;
	};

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
			return kOfxStatOK;
		}
		auto* interact = static_cast<OverlayInteract*>(props.getPointer(kOfxPropInstanceData).value_or(nullptr));
		if (action == Action::DestroyInstance) {
			props.setPointer(kOfxPropInstanceData, nullptr);
			delete interact;
			return kOfxStatOK;
		}
		return interact == nullptr ? kOfxStatReplyDefault : interact->dispatch(action, PropertySet(suites_.property, inArgs), PropertySet(suites_.property, outArgs));
	}

	/*! What the host was told about a context. */
	struct Described {
		std::deque<ClipDeclaration> clips;
		std::deque<ParamDeclaration> params;
		bool operator==(const Described&) const = default;
	};

	std::shared_ptr<const EffectRegistration> registration_;
	EffectMaker make_;
	FileLogger logger_;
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
	std::map<EffectKind, Described> described_;
	std::atomic<bool> coordinatesRefused_{false};
	LiveInstances<ImageEffect> effects_;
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
	const auto shared = std::make_shared<const EffectRegistration>(std::move(registration));
	return PluginRegistry::instance().add(shared->identifier, majors.size(), [&](int index, std::size_t ordinal) { return std::make_unique<NativeSlot>(index, shared, make, majors[ordinal]); });
}

OFXGRIP_NAMESPACE_END
