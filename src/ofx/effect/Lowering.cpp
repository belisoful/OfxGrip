// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/Lowering.hpp>

#include <ofxgrip/ofx/api/NatronExtensions.hpp>
#include <ofxgrip/ofx/api/NukeExtensions.hpp>
#include <ofxgrip/ofx/api/Actions.hpp>
#include <ofxgrip/ofx/api/Names.hpp>
#include <ofxgrip/ofx/api/SuiteApi.hpp>

#if defined(OFXGRIP_HAS_OPENCL)
#include <ofxgrip/gpu/OpenCLBackend.hpp>
#endif

#include "ofx-native-v1.5_aces-v1.3_ocio-v2.3.h"
#include "ofxColour.h"
#include "ofxImageEffect.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <map>
#include <mutex>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr double kUnbounded = 1.0e6;

const char* threadSafetyName(ThreadSafety safety) noexcept
{
	switch (safety) {
	case ThreadSafety::Unsafe: return kOfxImageEffectRenderUnsafe;
	case ThreadSafety::InstanceSafe: return kOfxImageEffectRenderInstanceSafe;
	case ThreadSafety::FullySafe: return kOfxImageEffectRenderFullySafe;
	}
	return kOfxImageEffectRenderInstanceSafe;
}

const char* fieldExtractionName(FieldExtraction extraction) noexcept
{
	switch (extraction) {
	case FieldExtraction::Doubled: return kOfxImageFieldDoubled;
	case FieldExtraction::Single: return kOfxImageFieldSingle;
	case FieldExtraction::Both: return kOfxImageFieldBoth;
	}
	return kOfxImageFieldDoubled;
}

bool isDouble(ParamType type) noexcept
{
	return type == ParamType::Double || type == ParamType::Double2D || type == ParamType::Double3D;
}

/*! The value for one dimension: its own, or the only one given, or the fallback. */
double dimension(const std::vector<double>& values, std::size_t index, double fallback) noexcept
{
	if (values.size() == 1) {
		return values.front();
	}
	return index < values.size() ? values[index] : fallback;
}

Error setNumber(const PropertySet& props, const char* name, bool integer, double value, int index)
{
	return integer ? props.setInt(name, static_cast<int>(std::lround(std::clamp(value, static_cast<double>(INT_MIN), static_cast<double>(INT_MAX)))), index) : props.setDouble(name, value, index);
}

void lowerExtensions(const std::vector<ExtensionProperty>& properties, const HostProfile& host, const PropertySet& props, DescribeReport& report)
{
	for (const ExtensionProperty& property : properties) {
		if (property.when != nullptr && !property.when(host)) {
			continue;
		}
		const char* name = property.name.c_str();
		if (const auto* number = std::get_if<int>(&property.value)) {
			props.trySetInt(name, *number, &report.rejected.names);
		} else if (const auto* text = std::get_if<std::string>(&property.value)) {
			props.trySetString(name, *text, &report.rejected.names);
		} else if (props.setStrings(name, std::get<std::vector<std::string>>(property.value))) {
			report.rejected.names.push_back(property.name);
		}
	}
}

/*! Writes the hard and the display range, always both (Q-RESOLVE-004). */
Error lowerRanges(const ParamDeclaration& d, ParamType type, const PropertySet& props)
{
	const bool integer = paramIsInteger(type);
	const bool wholeNumbers = paramIsInteger(d.type);
	const double hardLow = wholeNumbers ? static_cast<double>(INT_MIN / 2) : -kUnbounded;
	const double hardHigh = wholeNumbers ? static_cast<double>(INT_MAX / 2) : kUnbounded;
	double shownLow = 0;
	double shownHigh = 1;
	if (wholeNumbers) {
		shownHigh = 100;
	} else if (d.doubleType == DoubleType::Angle) {
		shownLow = -360;
		shownHigh = 360;
	} else if (d.type == ParamType::Double2D || d.type == ParamType::Double3D) {
		shownLow = -4096;
		shownHigh = 4096;
	}
	for (int i = 0; i < paramDimensions(type); ++i) {
		const auto n = static_cast<std::size_t>(i);
		const double low = dimension(d.minimum, n, hardLow);
		const double high = dimension(d.maximum, n, hardHigh);
		if (Error e = setNumber(props, kOfxParamPropMin, integer, low, i)) {
			return e;
		}
		if (Error e = setNumber(props, kOfxParamPropMax, integer, high, i)) {
			return e;
		}
		if (Error e = setNumber(props, kOfxParamPropDisplayMin, integer, dimension(d.displayMinimum, n, d.minimum.empty() ? shownLow : low), i)) {
			return e;
		}
		if (Error e = setNumber(props, kOfxParamPropDisplayMax, integer, dimension(d.displayMaximum, n, d.maximum.empty() ? shownHigh : high), i)) {
			return e;
		}
	}
	return Error::none();
}

/*! A default the host can read for as long as the bundle is loaded. OpenFX does not say when a
    host copies the bytes behind the pointer. */
OfxBytes* keptDefault(const Bytes& bytes)
{
	// In an optimized build GCC 13 warns of the `memcmp` in the vector's own order.
	struct Before {
		bool operator()(const Bytes& a, const Bytes& b) const
		{
			return std::ranges::lexicographical_compare(a, b, [](std::uint8_t x, std::uint8_t y) { return x < y; });
		}
	};
	static std::mutex mutex;
	static std::map<Bytes, OfxBytes, Before> kept;
	std::lock_guard<std::mutex> lock(mutex);
	const auto it = kept.try_emplace(bytes).first;
	it->second = {it->first.data(), it->first.size()};
	return &it->second;
}

Error lowerDefault(const ParamDeclaration& d, ParamType type, const PropertySet& props)
{
	const int dimensions = paramDimensions(type);
	if (dimensions > 0) {
		const std::vector<double> numbers = detail::valueNumbers(d.defaultValue);
		const bool opaque = d.type == ParamType::RGBA && numbers.empty();
		for (int i = 0; i < dimensions; ++i) {
			const auto n = static_cast<std::size_t>(i);
			const double value = n < numbers.size() ? numbers[n] : (opaque && i == 3 ? 1.0 : 0.0);
			if (Error e = setNumber(props, kOfxParamPropDefault, paramIsInteger(type), value, i)) {
				return e;
			}
		}
		return Error::none();
	}
	if (type == ParamType::Blob) {
		const Bytes* bytes = d.defaultValue.tryAs<Bytes>();
		if (bytes == nullptr || bytes->empty()) {
			return Error::none();
		}
		return props.setPointer(kOfxParamPropDefault, keptDefault(*bytes));
	}
	if (type == ParamType::StrChoice && d.defaultValue.empty()) {
		return d.options.empty() ? Error::none() : props.setString(kOfxParamPropDefault, d.options.front().value);
	}
	if (type == ParamType::String || type == ParamType::StrChoice || type == ParamType::Custom) {
		const std::string* text = d.defaultValue.tryAs<std::string>();
		return props.setString(kOfxParamPropDefault, text != nullptr ? *text : std::string());
	}
	return Error::none();
}

/*! Writes a property of a list of strings, whole or not at all. */
template <typename Owner, typename T>
void tryList(const Properties<Owner>& props, PropertyKey<Owner, std::vector<T>> key, const std::vector<T>& values, DescribeReport& report)
{
	if (!values.empty()) {
		props.trySet(key, values, report.rejected);
	}
}

Error lowerParametric(const ParamDeclaration& d, const Suites& suites, OfxParamSetHandle set, const Properties<ParamOwner>& props, DescribeReport& report)
{
	namespace key = prop::param;
	if (Error e = props.set(key::kParametricDimension, d.curves)) {
		return e;
	}
	props.trySet(key::kParametricRange, std::vector<double>{d.curveRange.x, d.curveRange.y}, report.rejected);
	std::vector<double> colours;
	for (const RGB& c : d.curveColours) {
		colours.insert(colours.end(), {c.r, c.g, c.b});
	}
	tryList(props, key::kParametricUIColour, colours, report);
	if (d.curvePoints.empty()) {
		return Error::none();
	}
	OfxParamHandle handle = nullptr;
	if (Error e = ParameterApiV1(suites).parameter(set, d.name, handle)) {
		return e;
	}
	const ParametricApiV1 api(suites);
	for (std::size_t curve = 0; curve < d.curvePoints.size(); ++curve) {
		if (d.curvePoints[curve].empty()) {
			continue;
		}
		const int index = static_cast<int>(curve);
		if (Error e = api.deleteAllPoints(handle, index)) {
			return e;
		}
		for (const Point2D& point : d.curvePoints[curve]) {
			if (Error e = api.addPoint(handle, index, 0, point, false)) {
				return e;
			}
		}
	}
	return Error::none();
}

Error lowerOptions(const ParamDeclaration& d, ParamType type, const Properties<ParamOwner>& props, DescribeReport& report)
{
	namespace key = prop::param;
	std::vector<std::string> labels;
	std::vector<std::string> values;
	std::vector<int> order;
	bool ordered = false;
	for (const ChoiceEntry& entry : d.options) {
		labels.push_back(sanitizeLabel(entry.label.empty() ? entry.value : entry.label, true));
		values.push_back(entry.value);
		order.push_back(entry.order.value_or(static_cast<int>(order.size())));
		ordered = ordered || entry.order.has_value();
	}
	if (!labels.empty()) {
		if (Error e = props.set(key::kChoiceOptions, labels)) {
			return e;
		}
	}
	if (type == ParamType::StrChoice && !values.empty()) {
		if (Error e = props.set(key::kChoiceEnum, values)) {
			return e;
		}
	}
	if (ordered) {
		props.trySet(key::kChoiceOrder, order, report.rejected);
	}
	return Error::none();
}

bool isPosition(DoubleType type) noexcept
{
	switch (type) {
	case DoubleType::X:
	case DoubleType::XAbsolute:
	case DoubleType::Y:
	case DoubleType::YAbsolute:
	case DoubleType::XY:
	case DoubleType::XYAbsolute:
		return true;
	default:
		return false;
	}
}

Error lowerParam(const ParamDeclaration& d, const HostProfile& host, const Suites& suites, OfxParamSetHandle set, OfxCustomParamInterpFuncV1* customInterpolation, DescribeReport& report)
{
	namespace key = prop::param;
	const std::optional<ParamType> type = hostParamType(d.type, host);
	if (!type) {
		report.omitted.push_back(d.name + " (the host has no " + ofxParamTypeName(d.type) + ")");
		return Error::none();
	}
	OfxPropertySetHandle handle = nullptr;
	if (Error e = ParameterApiV1(suites).define(set, ofxParamTypeName(*type), d.name, handle); e || handle == nullptr) {
		if (d.type == ParamType::StrChoice || d.type == ParamType::Blob || d.type == ParamType::Parametric) {
			report.omitted.push_back(d.name + " (the host refused " + ofxParamTypeName(d.type) + ")");
			return Error::none();
		}
		return Error::make(ErrorCode::HostCall, "Parameter definition failed").with("parameter", d.name).with("type", ofxParamTypeName(*type));
	}
	const PropertySet raw(suites.property, handle);
	const Properties<ParamOwner> props(raw);
	PropertyRejections& rejected = report.rejected;
	if (Error e = props.set(key::kLabel, sanitizeLabel(d.label.empty() ? d.name : d.label, true))) {
		return e;
	}
	props.trySet(key::kScriptName, d.scriptName.empty() ? d.name : d.scriptName, rejected);
	if (!d.hint.empty()) {
		props.trySet(key::kHint, sanitizeLabel(d.hint, false), rejected);
	}
	if (!d.parent.empty()) {
		props.trySet(key::kParent, d.parent, rejected);
	}
	lowerExtensions(d.extensionProperties, host, raw, report);
	if (*type == ParamType::Page) {
		return d.children.empty() ? Error::none() : props.set(key::kPageChildren, d.children);
	}
	props.trySet(key::kSecret, d.secret, rejected);
	props.trySet(key::kEnabled, d.enabled, rejected);
	if (*type == ParamType::Group) {
		props.trySet(key::kGroupOpen, d.open, rejected);
		return Error::none();
	}
	bool animates = paramAnimates(d, host);
	if (animates && *type == ParamType::Custom) {
		// OpenFX requires the interpolation callback on an animating custom parameter.
		animates = customInterpolation != nullptr && raw.setPointer(kOfxParamPropCustomInterpCallbackV1, reinterpret_cast<void*>(customInterpolation)).ok();
	}
	// Q-RESOLVE-015: written for every parameter.
	props.trySet(key::kAnimates, animates, rejected);
	props.trySet(key::kEvaluateOnChange, d.evaluateOnChange, rejected);
	if (*type == ParamType::PushButton) {
		return Error::none();
	}
	props.trySet(key::kPersistent, d.persistent, rejected);
	props.trySet(key::kCanUndo, d.canUndo, rejected);
	if (d.invalidation != CacheInvalidation::ValueChange) {
		props.trySet(key::kCacheInvalidation, std::string(ofxCacheInvalidationName(d.invalidation)), rejected);
	}
	if (isDouble(*type)) {
		if (d.doubleType != DoubleType::Plain) {
			props.trySet(key::kDoubleType, std::string(ofxDoubleTypeName(d.doubleType)), rejected);
		}
		if (d.defaultCoordinates == CoordinateSystem::Normalised) {
			props.trySet(key::kDefaultCoordinateSystem, std::string(kOfxParamCoordinatesNormalised), rejected);
		} else if (d.defaultCoordinates == CoordinateSystem::Canonical && isPosition(d.doubleType)) {
			// Q-NUKE-013: the host's own default is normalized for a position.
			props.trySet(key::kDefaultCoordinateSystem, std::string(kOfxParamCoordinatesCanonical), rejected);
		}
		if (d.increment) {
			props.trySet(key::kIncrement, std::vector<double>(static_cast<std::size_t>(paramDimensions(*type)), *d.increment), rejected);
		}
		if (d.digits || paramIsInteger(d.type)) {
			props.trySet(key::kDigits, d.digits.value_or(0), rejected);
		}
		if (d.timeMarker) {
			props.trySet(key::kShowTimeMarker, true, rejected);
		}
	}
	tryList(props, key::kDimensionLabels, d.dimensionLabels, report);
	switch (*type) {
	case ParamType::Double:
	case ParamType::Double2D:
	case ParamType::Double3D:
	case ParamType::Integer:
	case ParamType::Integer2D:
	case ParamType::Integer3D:
	case ParamType::RGB:
	case ParamType::RGBA:
		if (Error e = lowerRanges(d, *type, raw)) {
			return e;
		}
		break;
	case ParamType::Choice:
	case ParamType::StrChoice:
		if (Error e = lowerOptions(d, *type, props, report)) {
			return e;
		}
		break;
	case ParamType::String: {
		// Q-NUKE-009: a label the host does not save is a line the user cannot edit.
		const bool label = d.stringMode == StringMode::Label && host.has(Quirk::LabelStringNotPersistent);
		props.trySet(key::kStringMode, std::string(ofxStringModeName(label ? StringMode::SingleLine : d.stringMode)), rejected);
		if (label) {
			props.trySet(key::kEnabled, false, rejected);
		}
		if (d.stringMode == StringMode::FilePath || d.stringMode == StringMode::DirectoryPath) {
			props.trySet(key::kStringFilePathExists, d.filePathExists, rejected);
		}
		break;
	}
	case ParamType::Parametric:
		return lowerParametric(d, suites, set, props, report);
	default:
		break;
	}
	return lowerDefault(d, *type, raw);
}

Error lowerState(const Suites& suites, OfxParamSetHandle set, DescribeReport& report)
{
	namespace key = prop::param;
	OfxPropertySetHandle handle = nullptr;
	if (Error e = ParameterApiV1(suites).define(set, kOfxParamTypeString, kInstanceStateParameterKey, handle)) {
		return e;
	}
	const Properties<ParamOwner> props(PropertySet(suites.property, handle));
	props.trySet(key::kLabel, std::string("OfxGrip State"), report.rejected);
	props.trySet(key::kScriptName, std::string(kInstanceStateParameterKey), report.rejected);
	props.trySet(key::kSecret, true, report.rejected);
	props.trySet(key::kEnabled, true, report.rejected);
	props.trySet(key::kAnimates, false, report.rejected);
	props.trySet(key::kPersistent, true, report.rejected);
	props.trySet(key::kEvaluateOnChange, false, report.rejected);
	props.trySet(key::kCanUndo, false, report.rejected);
	props.trySet(key::kStringMode, std::string(kOfxParamStringIsSingleLine), report.rejected);
	return props.raw().setString(kOfxParamPropDefault, "");
}

/*! Two channels have a name per host, and none in OpenFX. */
void addComponents(Components components, const HostProfile& host, std::vector<std::string>& names)
{
	if (components != Components::XY) {
		names.emplace_back(ofxComponentsName(components));
		return;
	}
	if (host.capabilities.natron.present) {
		names.emplace_back(natron::kComponentXY);
	}
	if (host.capabilities.multiPlanar) {
		names.emplace_back(nuke::kComponentMotionVectors);
		names.emplace_back(nuke::kComponentStereoDisparity);
	}
}

Error lowerClip(const ClipDeclaration& clip, const HostProfile& host, const Suites& suites, OfxImageEffectHandle descriptor, DescribeReport& report)
{
	namespace key = prop::clip;
	OfxPropertySetHandle handle = nullptr;
	if (Error e = ImageEffectApiV1(suites).defineClip(descriptor, clip.name, handle)) {
		return e.with("clip", clip.name);
	}
	const Properties<ClipOwner> props(PropertySet(suites.property, handle));
	std::vector<std::string> components;
	for (Components c : clip.components) {
		addComponents(c, host, components);
	}
	if (components.empty()) {
		components.emplace_back(kOfxImageComponentRGBA);
	}
	if (Error e = props.set(key::kSupportedComponents, components)) {
		return e;
	}
	props.trySet(key::kLabel, sanitizeLabel(clip.label.empty() ? clip.name : clip.label, true), report.rejected);
	props.trySet(key::kOptional, clip.optional, report.rejected);
	props.trySet(key::kMask, clip.mask, report.rejected);
	props.trySet(key::kTemporalAccess, clip.temporalAccess, report.rejected);
	if (!clip.tiles) {
		props.trySet(key::kTiles, false, report.rejected);
	}
	if (clip.fieldExtraction != FieldExtraction::Doubled) {
		props.trySet(key::kFieldExtraction, std::string(fieldExtractionName(clip.fieldExtraction)), report.rejected);
	}
	lowerExtensions(clip.extensionProperties, host, props.raw(), report);
	return Error::none();
}

}  // namespace

std::optional<ParamType> hostParamType(ParamType type, const HostProfile& host) noexcept
{
	switch (type) {
	case ParamType::Integer2D:
		return host.has(Quirk::NoInteger2D3D) ? ParamType::Double2D : type;
	case ParamType::Integer3D:
		return host.has(Quirk::NoInteger2D3D) ? ParamType::Double3D : type;
	case ParamType::StrChoice:
		return host.capabilities.supportsStrChoice ? std::optional(type) : std::nullopt;
	case ParamType::Parametric:
		return host.has(Quirk::NoParametricParams) ? std::nullopt : std::optional(type);
	case ParamType::Blob:
		// Bytes parameters arrived in OpenFX 1.5.
		return host.apiVersionMajor > 1 || host.apiVersionMinor >= 5 ? std::optional(type) : std::nullopt;
	default:
		return type;
	}
}

bool paramAnimates(const ParamDeclaration& declaration, const HostProfile& host) noexcept
{
	if (!declaration.animates.value_or(true)) {
		return false;
	}
	const HostCapabilities& cap = host.capabilities;
	switch (declaration.type) {
	case ParamType::Boolean:
		return cap.supportsBooleanAnimation;
	case ParamType::Choice:
		return cap.supportsChoiceAnimation;
	case ParamType::StrChoice:
		return cap.supportsStrChoiceAnimation;
	case ParamType::String:
		return cap.supportsStringAnimation;
	case ParamType::Custom:
		return cap.supportsCustomAnimation;
	case ParamType::Parametric:
		return cap.supportsParametricAnimation;
	case ParamType::Blob:
	case ParamType::PushButton:
	case ParamType::Group:
	case ParamType::Page:
		return false;
	default:
		return true;
	}
}

std::optional<BitDepth> generatedDepth(const EffectDescriptor& effect, const HostProfile& host)
{
	const bool generates = std::find(effect.contexts.begin(), effect.contexts.end(), EffectKind::Generator) != effect.contexts.end() && std::all_of(effect.contexts.begin(), effect.contexts.end(), [](EffectKind kind) { return kind == EffectKind::Generator || kind == EffectKind::General; });
	if (!generates || !host.has(Quirk::GeneratorsGetEightBits)) {
		return std::nullopt;
	}
	const std::vector<std::string>& supported = host.capabilities.supportedPixelDepths;
	std::optional<BitDepth> deepest;
	for (const BitDepth depth : effect.depths) {
		if ((!deepest || depth > *deepest) && std::find(supported.begin(), supported.end(), ofxBitDepthName(depth)) != supported.end()) {
			deepest = depth;
		}
	}
	return deepest;
}

Error lowerEffect(const EffectDescriptor& effect, bool temporalAccess, const HostProfile& host, const Suites& suites, OfxImageEffectHandle descriptor, OfxPluginEntryPoint* overlayEntry, DescribeReport& report)
{
	namespace key = prop::effect;
	OfxPropertySetHandle handle = nullptr;
	if (Error e = ImageEffectApiV1(suites).propertySet(descriptor, handle)) {
		return e;
	}
	const Properties<EffectOwner> props(PropertySet(suites.property, handle));
	PropertyRejections& rejected = report.rejected;
	const std::string label = sanitizeLabel(effect.label, true);
	if (Error e = props.set(key::kLabel, label)) {
		return e;
	}
	props.trySet(key::kShortLabel, effect.shortLabel.empty() ? label : sanitizeLabel(effect.shortLabel, true), rejected);
	props.trySet(key::kLongLabel, label, rejected);
	if (Error e = props.set(key::kGrouping, sanitizeLabel(effect.grouping, true))) {
		return e;
	}
	if (!effect.description.empty()) {
		props.trySet(key::kDescription, sanitizeLabel(effect.description, !host.has(Quirk::MarkdownDescriptionsOK)), rejected);
	}
	std::vector<std::string> contexts;
	for (EffectKind context : effect.contexts) {
		contexts.emplace_back(ofxContextName(context));
	}
	if (Error e = props.set(key::kContexts, contexts)) {
		return e;
	}
	std::vector<std::string> depths;
	for (BitDepth depth : effect.depths) {
		depths.emplace_back(ofxBitDepthName(depth));
	}
	if (Error e = props.set(key::kPixelDepths, depths)) {
		return e;
	}
	if (Error e = props.set(key::kThreadSafety, threadSafetyName(effect.threadSafety))) {
		return e;
	}
	props.trySet(key::kHostFrameThreading, effect.hostFrameThreading, rejected);
	props.trySet(key::kSingleInstance, effect.singleInstance, rejected);
	if (effect.sequentialRender != SequentialRender::No) {
		props.trySet(key::kSequentialRender, static_cast<int>(effect.sequentialRender), rejected);
	}
	props.trySet(key::kMultiResolution, effect.multiResolution, rejected);
	props.trySet(key::kTiles, effect.tiles, rejected);
	// The host takes the depth a generator states only with this (Q-RESOLVE-065).
	props.trySet(key::kMultipleClipDepths, effect.multipleClipDepths || generatedDepth(effect, host).has_value(), rejected);
	props.trySet(key::kMultipleClipPixelAspects, effect.multipleClipPixelAspects, rejected);
	// A host calls frames-needed only for an effect that declares temporal access itself.
	props.trySet(key::kTemporalClipAccess, effect.temporalAccess || temporalAccess, rejected);
	if (!effect.clipPreferencesParams.empty()) {
		props.trySet(key::kClipPreferencesParams, effect.clipPreferencesParams, rejected);
	}
	props.trySet(key::kFieldRenderTwiceAlways, effect.fieldRenderTwiceAlways, rejected);
	bool openCL = effect.openCLRender;
#if defined(OFXGRIP_HAS_OPENCL)
	// A plug-in that cannot open the OpenCL library declares no OpenCL render, so the host hands
	// it CPU frames.
	if (openCL && host.capabilities.openCLRender && !opencl::OpenCLContext::runtimeAvailable()) {
		openCL = false;
		report.warnings.push_back("OpenCL renders are off: " + opencl::OpenCLContext::runtimeUnavailableReason());
	}
#endif
	props.trySet(key::kCpuRender, effect.cpuRender, rejected);
	props.trySet(key::kOpenGLRender, effect.openGLRender, rejected);
	props.trySet(key::kMetalRender, effect.metalRender, rejected);
	props.trySet(key::kCudaRender, effect.cudaRender, rejected);
	props.trySet(key::kCudaStream, effect.cudaStream, rejected);
	props.trySet(key::kOpenCLRender, openCL, rejected);
	if (effect.colourManagement && host.capabilities.colourManagement) {
		props.trySet(key::kColourManagementStyle, std::string(kOfxImageEffectColourManagementFull), rejected);
		props.trySet(key::kColourManagementConfigs, std::vector<std::string>{kOfxConfigIdentifier}, rejected);
	}
	lowerExtensions(effect.extensionProperties, host, props.raw(), report);
	if (effect.overlay && overlayEntry != nullptr && host.capabilities.supportsOverlays) {
		const char* name = host.suites.draw ? kOfxImageEffectPluginPropOverlayInteractV2 : kOfxImageEffectPluginPropOverlayInteractV1;
		if (Error e = props.raw().setPointer(name, reinterpret_cast<void*>(overlayEntry))) {
			report.warnings.push_back("The host refused the overlay: " + e.describe());
		}
	}
	return Error::none();
}

Error lowerContext(const ContextDescriptor& context, const std::string& label, const Suites& suites, OfxImageEffectHandle descriptor, OfxCustomParamInterpFuncV1* customInterpolation, DescribeReport& report)
{
	for (const ClipDeclaration& clip : context.clips()) {
		if (Error e = lowerClip(clip, context.host(), suites, descriptor, report)) {
			return e;
		}
	}
	ClipDeclaration output;
	output.name = kClipOutput;
	output.components = context.outputComponents();
	if (Error e = lowerClip(output, context.host(), suites, descriptor, report)) {
		return e;
	}
	OfxParamSetHandle set = nullptr;
	if (Error e = ImageEffectApiV1(suites).paramSet(descriptor, set)) {
		return e;
	}
	for (const std::unique_ptr<Component>& component : context.components()) {
		if (Error e = component->describeToHost(suites, descriptor)) {
			return e;
		}
	}
	std::vector<std::string> topLevel;
	std::vector<std::string> absent;
	bool paged = false;
	for (const ParamDeclaration& declaration : context.params().declarations()) {
		if (declaration.type == ParamType::Page) {
			paged = true;
			continue;
		}
		if (declaration.hostControlled) {
			continue;
		}
		const std::size_t omitted = report.omitted.size();
		if (Error e = lowerParam(declaration, context.host(), suites, set, customInterpolation, report)) {
			return e;
		}
		if (report.omitted.size() != omitted) {
			absent.push_back(declaration.name);
		} else if (declaration.parent.empty()) {
			topLevel.push_back(declaration.name);
		}
	}
	// The pages come last, when it is known which parameters the host has.
	for (const ParamDeclaration& declaration : context.params().declarations()) {
		if (declaration.type != ParamType::Page) {
			continue;
		}
		ParamDeclaration page = declaration;
		std::erase_if(page.children, [&](const std::string& child) { return std::find(absent.begin(), absent.end(), child) != absent.end(); });
		if (Error e = lowerParam(page, context.host(), suites, set, customInterpolation, report)) {
			return e;
		}
	}
	if (Error e = lowerState(suites, set, report)) {
		return e;
	}
	topLevel.emplace_back(kInstanceStateParameterKey);
	if (const char* required = requiredParameterName(context.context())) {
		OfxPropertySetHandle handle = nullptr;
		if (Error e = ParameterApiV1(suites).define(set, kOfxParamTypeDouble, required, handle)) {
			return e;
		}
	}
	if (!paged && !topLevel.empty() && context.host().capabilities.maxPages > 0) {
		OfxPropertySetHandle handle = nullptr;
		if (ParameterApiV1(suites).define(set, kOfxParamTypePage, "ofxgrip_page", handle).ok()) {
			const Properties<ParamOwner> props(PropertySet(suites.property, handle));
			props.trySet(prop::param::kLabel, sanitizeLabel(label, true), report.rejected);
			props.trySet(prop::param::kPageChildren, topLevel, report.rejected);
		}
	}
	return Error::none();
}

OFXGRIP_NAMESPACE_END
