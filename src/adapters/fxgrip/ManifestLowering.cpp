// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "ManifestLowering.hpp"

#include <ofxgrip/adapters/fxgrip/About.hpp>
#include <ofxgrip/core/ColorGamut.hpp>
#include <ofxgrip/adapters/fxgrip/Debug.hpp>
#include <ofxgrip/core/Divider.hpp>
#include <ofxgrip/adapters/fxgrip/Licensing.hpp>
#include <ofxgrip/adapters/fxgrip/Presets.hpp>
#include <ofxgrip/ofx/components/FontMenu.hpp>
#include <ofxgrip/ofx/api/Actions.hpp>
#include <ofxgrip/ofx/api/ResolveExtensions.hpp>
#include <ofxgrip/ofx/effect/FrameworkParams.hpp>

#include "ofxParam.h"

#include <algorithm>
#include <map>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

bool excludedOnHost(const ParameterSpec& spec, const HostProfile& profile)
{
	auto excluded = [&](std::string_view host) {
		auto it = spec.hosts.find(std::string(host));
		return it != spec.hosts.end() && it->second.exclude;
	};
	return excluded("ofx") || excluded(toString(profile.family));
}

std::string labelOnHost(const ParameterSpec& spec, const HostProfile& profile)
{
	auto it = spec.hosts.find(std::string(toString(profile.family)));
	if (it != spec.hosts.end() && it->second.label) {
		return *it->second.label;
	}
	return spec.label.empty() ? spec.key : spec.label;
}

bool animatesOnHost(const ParameterSpec& spec, const HostProfile& profile)
{
	if (spec.hostFlags.has(HostFlag::NotAnimatable)) {
		return false;
	}
	switch (spec.type) {
	case ParameterType::Toggle:
	case ParameterType::Switch:
		return profile.capabilities.supportsBooleanAnimation;
	case ParameterType::Menu:
	case ParameterType::Presets:
		return profile.capabilities.supportsChoiceAnimation;
	case ParameterType::String:
	case ParameterType::Banner:
	case ParameterType::Status:
	case ParameterType::Capsule:
	case ParameterType::Divider:
		return false;
	case ParameterType::Custom:
	case ParameterType::PathID:
	case ParameterType::Gradient:
	case ParameterType::Curves:
	case ParameterType::Histogram:
		return profile.capabilities.supportsCustomAnimation;
	case ParameterType::FontMenu:
	case ParameterType::ObjectTracker:
		return false;
	case ParameterType::Group:
	case ParameterType::Section:
	case ParameterType::PushButton:
	case ParameterType::Help:
	case ParameterType::Analyzer:
		return false;
	default:
		return true;
	}
}

/*! The native type of a manifest type, or nothing when it has no OpenFX form. */
std::optional<ParamType> paramTypeFor(ParameterType type, const HostProfile& profile)
{
	const char* name = ofxParameterTypeFor(type, profile);
	for (int t = 0; name != nullptr && t <= static_cast<int>(ParamType::Page); ++t) {
		if (std::string_view(ofxParamTypeName(static_cast<ParamType>(t))) == name) {
			return static_cast<ParamType>(t);
		}
	}
	return std::nullopt;
}

/*! The numbers of a range: one for every dimension, one per dimension, or none. */
std::vector<double> rangeNumbers(const std::vector<double>& values, ParamType type)
{
	return values.size() == 1 || values.size() == static_cast<std::size_t>(paramDimensions(type)) ? values : std::vector<double>{};
}

/*! The default in the kind of value the type holds. */
Value defaultFor(const ParameterSpec& spec, ParamType type)
{
	const Value& v = spec.defaultValue;
	switch (type) {
	case ParamType::Double:
		return Value(v.toDouble(0.0));
	case ParamType::Integer:
	case ParamType::Choice:
		return Value(v.toInt(0));
	case ParamType::Boolean:
		return Value(v.toBool(false));
	case ParamType::Double2D:
		return Value(v.is<Point2D>() ? v.as<Point2D>() : Point2D{});
	case ParamType::Double3D:
		return Value(v.is<Point3D>() ? v.as<Point3D>() : Point3D{});
	case ParamType::RGB:
		if (const RGBA* c = v.tryAs<RGBA>()) {
			return Value(RGB{c->r, c->g, c->b});
		}
		return Value(v.is<RGB>() ? v.as<RGB>() : RGB{});
	case ParamType::RGBA:
		if (const RGB* c = v.tryAs<RGB>()) {
			return Value(RGBA{c->r, c->g, c->b, 1.0});
		}
		return Value(v.is<RGBA>() ? v.as<RGBA>() : RGBA{});
	case ParamType::String:
	case ParamType::Custom:
		if (spec.type == ParameterType::Banner && v.empty()) {
			const auto title = spec.meta.find("title");
			return Value(title == spec.meta.end() ? spec.label : title->second.is<std::string>() ? title->second.as<std::string>() : title->second.toString());
		}
		if (spec.type == ParameterType::Divider && v.empty()) {
			return Value(DividerLayout::fromMeta(spec.meta).labelLine());
		}
		return Value(v.is<std::string>() ? v.as<std::string>() : std::string());
	default:
		return Value();
	}
}

/*! The families a font menu lists: the spec's own options, or the system's. A name the strict
    label sanitizer would change is left out, so every label equals the value it stands for. */
std::vector<std::string> fontMenuFamilies(const ParameterSpec& spec, const ManifestSources& sources)
{
	std::vector<std::string> names;
	if (!spec.options.empty()) {
		for (const ChoiceOption& option : spec.options) {
			names.push_back(option.key);
		}
	} else {
		names = sources.systemFonts();
	}
	std::erase_if(names, [](const std::string& name) { return name.empty() || sanitizeLabel(name, true) != name; });
	const std::string fallback = spec.defaultValue.is<std::string>() ? spec.defaultValue.as<std::string>() : std::string();
	if (names.empty() && !fallback.empty() && sanitizeLabel(fallback, true) == fallback) {
		names.push_back(fallback);
	}
	return names;
}

void declareFontMenu(const ParameterSpec& spec, const std::vector<std::string>& families, ParamDeclaration& menu, ParamSetDescriptor& params)
{
	for (const std::string& family : families) {
		menu.options.push_back({family, family, std::nullopt});
	}
	const std::string wanted = spec.defaultValue.is<std::string>() ? spec.defaultValue.as<std::string>() : std::string();
	const auto found = std::find(families.begin(), families.end(), wanted);
	const std::size_t index = found == families.end() ? 0 : static_cast<std::size_t>(found - families.begin());
	if (menu.type == ParamType::StrChoice) {
		menu.defaultValue = Value(families[index]);
		return;
	}
	menu.defaultValue = Value(static_cast<int>(index));
	ParamDeclaration& family = FrameworkParams::declare(params, fontFamilyParameterName(spec.key), ParamType::String);
	family.label = spec.label.empty() ? spec.key : spec.label;
	family.secret = true;
	family.animates = false;
	family.evaluateOnChange = false;
	family.defaultValue = Value(families[index]);
}

/*! What every type has. */
void declareCommon(const ParameterSpec& spec, const HostProfile& host, ParamDeclaration& d)
{
	// A parameter shown only in debug mode starts hidden, and the debug menu reveals it.
	const bool hidden = spec.hostFlags.has(HostFlag::Hidden) || spec.appFlags.has(AppFlag::InDebugMode);
	// A display-only control is a disabled parameter that the effect writes into.
	const bool displayOnly = spec.type == ParameterType::Status || spec.type == ParameterType::Capsule || spec.type == ParameterType::Progress || spec.type == ParameterType::Banner || spec.type == ParameterType::Divider || spec.type == ParameterType::TrackingOpacity;
	d.label = labelOnHost(spec, host);
	d.hint = spec.hint;
	d.secret = hidden;
	d.enabled = !(spec.hostFlags.has(HostFlag::Disabled) || displayOnly);
	// The framework drives Tracking Opacity, so it neither animates nor takes the user's edits.
	d.animates = spec.type != ParameterType::TrackingOpacity && animatesOnHost(spec, host);
	d.persistent = !spec.hostFlags.has(HostFlag::DontSave);
	d.evaluateOnChange = !spec.hostFlags.has(HostFlag::NoEvaluateOnChange);
	d.canUndo = !spec.hostFlags.has(HostFlag::NoUndo);
}

void declareTyped(const EffectManifest& manifest, const ManifestSources& sources, const ParameterSpec& spec, ParamDeclaration& d)
{
	d.minimum = rangeNumbers(spec.minimum, d.type);
	d.maximum = rangeNumbers(spec.maximum, d.type);
	d.displayMinimum = rangeNumbers(spec.displayMinimum, d.type);
	d.displayMaximum = rangeNumbers(spec.displayMaximum, d.type);
	d.defaultValue = defaultFor(spec, d.type);
	switch (d.type) {
	case ParamType::Double:
	case ParamType::Double2D:
	case ParamType::Double3D:
		if (spec.type == ParameterType::Angle) {
			d.doubleType = DoubleType::Angle;
		} else if (d.type == ParamType::Double2D) {
			d.doubleType = DoubleType::XYAbsolute;
		}
		d.defaultCoordinates = spec.fractionalDefault ? CoordinateSystem::Normalised : CoordinateSystem::HostDefault;
		if (spec.increment > 0) {
			d.increment = spec.increment;
		}
		d.digits = spec.digits;
		break;
	case ParamType::Choice: {
		// The menu lists the presets present now. A host that freezes options after describe
		// (Q-RESOLVE-021) shows new user presets after a restart.
		const std::vector<ChoiceOption> options =
		    spec.type == ParameterType::Presets ? presetMenuOptions(presetMenuEntriesForTag(manifest, sources.bundlePath, sources.userSupportDirectory, spec.tags.empty() ? std::string() : spec.tags.front(), showsPresetBrowser(spec))) : spec.options;
		for (const ChoiceOption& option : options) {
			d.options.push_back({option.label.empty() ? option.key : option.label, option.key, std::nullopt});
		}
		break;
	}
	case ParamType::Group:
		// A section is an open group with its title as the label.
		d.open = spec.type == ParameterType::Section || !spec.hostFlags.has(HostFlag::Collapsed);
		break;
	case ParamType::String: {
		const auto multiline = spec.meta.find("multiline");
		if (spec.type == ParameterType::Banner || spec.type == ParameterType::Divider) {
			d.stringMode = StringMode::Label;
		} else if (multiline != spec.meta.end() && multiline->second.toBool(false)) {
			d.stringMode = StringMode::MultiLine;
		}
		break;
	}
	default:
		break;
	}
}

}  // namespace

std::string fontFamilyParameterName(std::string_view key)
{
	return fontFamilyParameter(key);
}

const char* ofxParameterTypeFor(ParameterType type, const HostProfile& profile) noexcept
{
	switch (type) {
	case ParameterType::Float:
	case ParameterType::Angle:
	case ParameterType::Percent:
	case ParameterType::Progress:
	case ParameterType::TrackingOpacity:
		return kOfxParamTypeDouble;
	case ParameterType::Int:
	case ParameterType::Random:
		return kOfxParamTypeInteger;
	case ParameterType::Toggle:
	case ParameterType::Switch:
		return kOfxParamTypeBoolean;
	case ParameterType::Point:
		return kOfxParamTypeDouble2D;
	case ParameterType::Point3D:
		return kOfxParamTypeDouble3D;
	case ParameterType::RGB:
		return kOfxParamTypeRGB;
	case ParameterType::RGBA:
		return kOfxParamTypeRGBA;
	case ParameterType::String:
	case ParameterType::Banner:
	case ParameterType::Status:
	case ParameterType::Capsule:
	case ParameterType::Divider:
		return kOfxParamTypeString;
	case ParameterType::Menu:
	case ParameterType::Presets:
		return kOfxParamTypeChoice;
	case ParameterType::FontMenu:
		// A string-valued choice keeps the family name in the project. A plain choice keeps an
		// index into this machine's list.
		return profile.capabilities.supportsStrChoice ? kOfxParamTypeStrChoice : kOfxParamTypeChoice;
	case ParameterType::PushButton:
	case ParameterType::Help:
	case ParameterType::Analyzer:
		return kOfxParamTypePushButton;
	case ParameterType::Group:
	case ParameterType::Section:
		return kOfxParamTypeGroup;
	case ParameterType::Custom:
	case ParameterType::PathID:
	case ParameterType::Gradient:
	case ParameterType::Curves:
	case ParameterType::Histogram:
	case ParameterType::ObjectTracker:
		return kOfxParamTypeCustom;
	default:
		return nullptr;
	}
}

std::vector<ParameterSpec> frameworkParameters(const EffectManifest& manifest, bool debugAllowed)
{
	std::vector<ParameterSpec> out;
	if (manifest.capabilities.colorManagement) {
		std::vector<ChoiceOption> options{{"automatic", "Automatic"}};
		for (const ColorSpaceChoice& choice : colorSpaceChoices()) {
			options.push_back({std::string(choice.ofxName), std::string(choice.label)});
		}
		ParameterSpec space = ParameterSpec::menuParam(kParameterIdColorSpace, kColorSpaceParameterKey, "Color Space", std::move(options), 0);
		space.hostFlags = HostFlag::NotAnimatable;
		out.push_back(std::move(space));
	}
	if (!manifest.about.empty()) {
		out.push_back(aboutMenuParameter(manifest.about, kParameterIdAboutMenu, kAboutMenuParameterKey));
	}
	if (debugAllowed && manifest.property("debugMenu", false)) {
		out.push_back(debugMenuParameter(kParameterIdDebugMenu, kDebugMenuParameterKey, !manifest.licensing.empty()));
	}
	if (!manifest.licensing.empty()) {
		std::shared_ptr<LicensingProvider> provider = createLicensingProvider(manifest.licensing);
		out.push_back(licenseStatusParameter(kParameterIdLicenseStatus, kLicenseStatusParameterKey));
		out.push_back(licensingMenuParameter(manifest.licensing, provider.get(), kParameterIdLicensingMenu, kLicensingMenuParameterKey));
	}
	if (manifest.property("channel", false)) {
		ParameterSpec channel = ParameterSpec::intParam(kParameterIdChannel, kChannelParameterKey, "OfxGrip Channel", 0, 0, kChannelNudgeModulus - 1);
		channel.hostFlags = HostFlag::Hidden | HostFlag::NotAnimatable | HostFlag::NoEvaluateOnChange | HostFlag::NoUndo;
		channel.appFlags = AppFlag::PresetNoValue | AppFlag::PresetNoTags | AppFlag::PresetNoMeta | AppFlag::NoDebug;
		out.push_back(std::move(channel));
	}
	ParameterSpec state = ParameterSpec::stringParam(kParameterIdInstanceState, kInstanceStateParameterKey, "OfxGrip State", "");
	state.hostFlags = HostFlag::Hidden | HostFlag::NotAnimatable | HostFlag::NoEvaluateOnChange | HostFlag::NoUndo;
	state.appFlags = AppFlag::NoState | AppFlag::PresetNoValue | AppFlag::PresetNoTags | AppFlag::PresetNoMeta;
	out.push_back(std::move(state));
	return out;
}

void describeManifest(const EffectManifest& manifest, EffectDescriptor& effect)
{
	const EffectIdentity& identity = manifest.identity;
	const Capabilities& cap = manifest.capabilities;
	effect.label = identity.name;
	effect.shortLabel = identity.shortName;
	effect.grouping = identity.grouping;
	effect.description = identity.description;
	effect.contexts = {identity.kind};
	for (const EffectKind extra : identity.extraContexts) {
		if (std::find(effect.contexts.begin(), effect.contexts.end(), extra) == effect.contexts.end()) {
			effect.contexts.push_back(extra);
		}
	}
	effect.depths = cap.depths;
	effect.threadSafety = cap.threadSafety;
	effect.hostFrameThreading = cap.hostFrameThreading;
	effect.tiles = cap.supportsTiles;
	effect.multiResolution = cap.supportsMultiResolution;
	effect.temporalAccess = cap.temporalClipAccess;
	effect.frameVarying = cap.frameVarying;
	effect.fieldRenderTwiceAlways = cap.fieldRenderTwiceAlways;
	effect.cpuRender = cap.cpuRender;
	effect.metalRender = cap.metalRender;
	effect.cudaRender = cap.cudaRender;
	effect.cudaStream = cap.cudaStream;
	effect.openCLRender = cap.openCLRender;
	effect.openGLRender = cap.openGLRender;
	effect.overlay = manifest.property("overlay", false);
	effect.colourManagement = cap.colorManagement;
	effect.extensionProperties.push_back({resolve::kPropNoSpatialAwareness, cap.noSpatialAwareness ? "true" : "false"});
}

void declareManifestClips(const EffectManifest& manifest, ContextDescriptor& context, ManifestReport& report)
{
	std::vector<std::string> order;
	for (const ClipSpec& clip : manifest.clipsFor(context.context())) {
		const ClipSpec* declared = manifest.findClip(clip.name);
		if (declared != nullptr && !declared->optional && clip.optional) {
			report.warnings.push_back("Clip " + clip.name + " is optional in the " + std::string(toString(context.context())) + " context; only a general effect can require it");
		}
		const std::vector<std::string> supplied = context.clipNames();
		ClipBuilder builder = std::find(supplied.begin(), supplied.end(), clip.name) != supplied.end() ? context.clip(clip.name) : context.addClip(clip.name);
		builder.label(clip.label).optional(clip.optional).mask(clip.isMask).temporalAccess(clip.temporalAccess);
		if (!clip.components.empty()) {
			builder.components(clip.components);
		}
		order.push_back(clip.name);
	}
	context.orderClips(order);
}

Error declareManifestParameters(const EffectManifest& manifest, const ManifestSources& sources, ContextDescriptor& context, ManifestReport& report)
{
	const HostProfile& host = context.host();
	ParamSetDescriptor& params = context.params();
	const char* required = requiredParameterName(context.context());
	std::map<ParameterId, std::string> groups;
	for (const ParameterSpec& spec : sources.parameters) {
		if (excludedOnHost(spec, host)) {
			report.omitted.push_back(spec.key + " (excluded on " + std::string(toString(host.family)) + ")");
			continue;
		}
		const std::optional<ParamType> type = paramTypeFor(spec.type, host);
		if (!type) {
			const bool clip = spec.type == ParameterType::ImageRef;
			report.omitted.push_back(spec.key + (clip ? std::string(" (declared as an input clip)") : " (" + std::string(toString(spec.type)) + " has no OpenFX form)"));
			continue;
		}
		const bool state = spec.id == kParameterIdInstanceState;
		std::vector<std::string> families;
		if (spec.type == ParameterType::FontMenu) {
			families = fontMenuFamilies(spec, sources);
			if (families.empty()) {
				report.omitted.push_back(spec.key + " (the system lists no fonts)");
				continue;
			}
		}
		if (sources.bus != nullptr) {
			ApiEvent pre(EventId::ApiParameterAddPre, spec.id);
			pre.spec = &spec;
			// The native layer declares the state for every effect, so a veto cannot leave it out.
			if (Error e = sources.bus->post(pre); e && !state) {
				report.omitted.push_back(spec.key + " (vetoed: " + e.message() + ")");
				continue;
			}
		}
		if (required != nullptr && spec.key == required) {
			// An effect may declare the parameter itself, to read it by ID.
			if (*type != ParamType::Double) {
				return Error::make(ErrorCode::InvalidManifest, "The parameter OpenFX requires in this context must be a double").with("parameter", spec.key);
			}
			context.contextParameter().id(spec.id);
		} else if (!state) {
			ParamDeclaration& declaration = FrameworkParams::declare(params, spec.key, *type, spec.id);
			declareCommon(spec, host, declaration);
			if (*type == ParamType::Group) {
				groups[spec.id] = spec.key;
			}
			if (spec.type == ParameterType::FontMenu) {
				declareFontMenu(spec, families, declaration, params);
			} else {
				declareTyped(manifest, sources, spec, declaration);
			}
		}
		if (sources.bus != nullptr) {
			ApiEvent added(EventId::ApiParameterAdd, spec.id);
			added.spec = &spec;
			sources.bus->post(added);
		}
	}
	// A group can follow its members in the list. One that was left out leaves them at the top level.
	std::map<ParameterId, ParameterId> parents;
	for (const ParameterSpec& spec : sources.parameters) {
		parents[spec.id] = spec.parent;
	}
	for (ParamDeclaration& declaration : FrameworkParams::declarations(params)) {
		if (const auto group = groups.find(parents[declaration.id]); group != groups.end()) {
			declaration.parent = group->second;
		}
	}
	return Error::none();
}

OFXGRIP_FXGRIP_NAMESPACE_END
