// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The test plug-ins of the baseline. Together they declare every parameter type, load every
// framework extension, and use the kernel, inference, and Space bases. An identifier, a UUID, a
// parameter ID, or a key here is part of the saved projects under `projects/` and never changes.
#include "BaselineSession.hpp"

#include <ofxgrip/core/Divider.hpp>
#include <ofxgrip/core/LicensingProviders.hpp>
#include <ofxgrip/core/ObjectTrackerData.hpp>
#include <ofxgrip/core/ParameterExtension.hpp>
#include <ofxgrip/core/Path.hpp>
#include <ofxgrip/core/VersioningExtension.hpp>
#include <ofxgrip/ofx/Descriptor.hpp>
#include <ofxgrip/ofx/InferenceEffect.hpp>
#include <ofxgrip/ofx/InferenceGenerator.hpp>
#include <ofxgrip/ofx/InferenceVideoEffect.hpp>
#include <ofxgrip/ofx/KernelEffect.hpp>
#include <ofxgrip/ofx/SpaceEffect.hpp>

#include "ofxParam.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <filesystem>
#include <sstream>

OFXGRIP_DECLARE_KERNEL(GripBlur);

namespace ofxgrip::baseline {

using namespace minihost;

namespace {

EffectManifest manifestFor(const std::string& name, unsigned number, EffectKind kind = EffectKind::Filter)
{
	EffectManifest m;
	m.identity.ofxId = "com.belisoful.ofxgrip.baseline." + name;
	char uuid[37];
	std::snprintf(uuid, sizeof uuid, "BA5E0000-0000-0000-0000-%012u", number);
	m.identity.uuid = uuid;
	m.identity.name = "Baseline " + name;
	m.identity.shortName = name;
	m.identity.grouping = "OfxGrip Baseline";
	m.identity.description = "A baseline test plug-in <" + name + ">";
	m.identity.author = "Belisoful";
	m.identity.productId = "baseline";
	m.identity.kind = kind;
	m.version = Version{1, 2, 3};
	m.capabilities.depths = {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float};
	return m;
}

ParameterSpec plain(ParameterId id, const std::string& key, ParameterType type, Value defaultValue = {})
{
	ParameterSpec spec;
	spec.id = id;
	spec.key = key;
	spec.type = type;
	spec.label = "The " + key;
	spec.defaultValue = std::move(defaultValue);
	return spec;
}

/*! Writes the first input plus `offset`, or `offset` alone without one. */
Error drawOffset(RenderContext& context, double offset)
{
	const InputImage* source = context.source();
	const ImageView& out = context.output;
	const RectI window = context.args.renderWindow;
	const std::size_t components = componentCount(out.desc.components);
	for (int y = window.y1; y < window.y2; ++y) {
		for (int x = window.x1; x < window.x2; ++x) {
			std::uint8_t* to = out.pixel(x, y);
			const std::uint8_t* from = source != nullptr && source->connected ? source->view.pixel(x, y) : nullptr;
			for (std::size_t c = 0; to != nullptr && c < components; ++c) {
				const double value = from != nullptr ? readComponent(from, source->view.desc.depth, c) : 0.0;
				writeComponent(to, out.desc.depth, c, c == 3 ? 1.0f : static_cast<float>(value + offset));
			}
		}
	}
	return Error::none();
}

/*! Notes every value of the snapshot, so a render's record shows what the render reads. */
void noteSnapshot(const RenderContext& context)
{
	const RenderInfo& info = context.snapshot.info();
	Tap::shared().note("snapshot @" + number(info.time) + " scale " + number(info.renderScale.x) + " rate " + number(info.frameRate) + " duration " + number(info.effectDuration) + " license "
	                   + std::to_string(static_cast<int>(context.snapshot.license())) + (info.colourspace.empty() ? "" : " colourspace " + info.colourspace));
	for (const auto& [id, value] : context.snapshot.values()) {
		Tap::shared().note("snapshot #" + std::to_string(id) + " " + formatted(value));
	}
}

// ---- parameters ---------------------------------------------------------------------------------

enum : ParameterId {
	kAmount = 100,
	kReset = 101,
};

class ParametersEffect : public Effect {
public:
	Error onParameterClicked(ParameterId id) override
	{
		Tap::shared().note("effect clicked " + std::to_string(id));
		return services().feedback().message(MessageKind::Message, "clicked", "clicked");
	}
	Error onInstanceChanged(const ChangeEvent& change) override
	{
		Tap::shared().note("effect changed " + change.name);
		return Error::none();
	}
	Error render(RenderContext& context) override
	{
		noteSnapshot(context);
		return drawOffset(context, context.snapshot.number(kAmount) * 0.1);
	}
};

EffectManifest parametersManifest()
{
	EffectManifest m = manifestFor("Parameters", 1);
	m.identity.extraContexts = {EffectKind::General, EffectKind::Generator};
	m.capabilities.metalRender = true;
	m.capabilities.noSpatialAwareness = true;
	m.clips = {ClipSpec{"Source", "Source", false, false, false, {Components::RGBA}}, ClipSpec{"Matte", "The Matte", true, true, false, {Components::Alpha, Components::RGBA}}};
	auto& p = m.parameters;
	p.push_back(ParameterSpec::floatParam(kAmount, "amount", "Amount", 0.5, 0, 10).withDisplayRange(0, 2).withHint("How <much>.").withTags({"look", "main"}).withMeta("unit", Value("stops")).withResetValue(Value(0.75)));
	p.push_back(ParameterSpec::intParam(kReset, "count", "Count", 3, -5, 20));
	p.push_back(ParameterSpec::boolParam(102, "enabled", "Enabled", true));
	p.push_back(ParameterSpec::angleParam(103, "angle", "Angle", 45));
	p.push_back(ParameterSpec::percentParam(104, "percent", "Percent", 0.5));
	p.push_back(ParameterSpec::pointParam(105, "point", "Point", {3, 4}));
	p.push_back(plain(106, "point3d", ParameterType::Point3D, Value(Point3D{1, 2, 3})));
	ParameterSpec rgb = ParameterSpec::rgbParam(107, "rgb", "RGB", {0.25, 0.5, 0.75});
	rgb.alphaParameter = 104;
	p.push_back(rgb);
	p.push_back(ParameterSpec::rgbaParam(108, "rgba", "RGBA", {1, 0.5, 0.25, 0.5}));
	p.push_back(ParameterSpec::stringParam(109, "text", "Text", "hello \"there\""));
	ParameterSpec multiline = ParameterSpec::stringParam(110, "multiline", "Multiline", "one\ntwo");
	multiline.meta["multiline"] = Value(true);
	p.push_back(multiline);
	TargetPreset soft;
	soft.values["amount"] = Value(1.5);
	soft.flags["count"] = {"+disabled"};
	soft.labels["percent"] = "Softness";
	soft.tags["angle"] = {"soft"};
	soft.meta["angle"]["mode"] = Value("soft");
	TargetPreset hard;
	hard.values["amount"] = Value(0.25);
	hard.flags["count"] = {"-disabled"};
	hard.labels["percent"] = "Hardness";
	p.push_back(ParameterSpec::menuParam(111, "mode", "Mode", {{"hard", "Hard"}, {"soft", "Soft"}, {"none", "None"}}, 2).withTargetPreset("soft", soft).withTargetPreset("hard", hard));
	p.push_back(ParameterSpec::buttonParam(112, "button", "Button"));
	const ParameterSpec random = ParameterSpec::randomParam(113, "random", "Random", 7, 0, 100);
	p.push_back(random);
	p.push_back(ParameterSpec::rerollButton(114, random));
	p.push_back(ParameterSpec::groupParam(115, "group", "Group",
	                                      {ParameterSpec::floatParam(116, "inner", "Inner", 0.1, 0, 1).withVisibleWhen("enabled"), ParameterSpec::floatParam(117, "gated", "Gated", 0.2, 0, 1).withEnabledWhen("mode == 'soft'"),
	                                       ParameterSpec::groupParam(118, "nested", "Nested", {ParameterSpec::intParam(119, "deep", "Deep", 1, 0, 5)})})
	                .withFlags(HostFlags(HostFlag::Collapsed)));
	p.push_back(plain(120, "section", ParameterType::Section));
	ParameterSpec font = ParameterSpec::fontParam(121, "font", "Font", "Baseline Sans");
	font.options = {{"Baseline Mono", "Baseline Mono"}, {"Baseline Sans", "Baseline Sans"}, {"Baseline Serif", "Baseline Serif"}};
	p.push_back(font);
	p.push_back(ParameterSpec::pathParam(122, "path", "Path"));
	p.push_back(ParameterSpec::gradientParam(123, "gradient", "Gradient"));
	p.push_back(ParameterSpec::histogramParam(124, "histogram", "Histogram"));
	p.push_back(plain(125, "custom", ParameterType::Custom, Value("payload")));
	p.push_back(plain(126, "help", ParameterType::Help));
	p.push_back(plain(127, "image", ParameterType::ImageRef));
	p.push_back(plain(128, "blob", ParameterType::Blob, Value(Bytes{1, 2, 3})));
	p.push_back(plain(129, "capsule", ParameterType::Capsule, Value("New")));
	ParameterSpec banner = plain(130, "banner", ParameterType::Banner);
	banner.meta["title"] = Value("A banner");
	p.push_back(banner);
	p.push_back(plain(131, "status", ParameterType::Status, Value("Ready")));
	p.push_back(plain(132, "progress", ParameterType::Progress, Value(0.0)));
	p.push_back(plain(133, "switch", ParameterType::Switch, Value(true)));
	ParameterSpec divider = plain(134, "divider", ParameterType::Divider);
	DividerLayout{0.5, 4, 4}.writeMeta(divider.meta);
	p.push_back(divider);
	p.push_back(plain(135, "web", ParameterType::WebView));
	p.push_back(plain(136, "video", ParameterType::VideoView));
	p.push_back(plain(137, "live", ParameterType::LiveImage));
	ParameterSpec tracking = ParameterSpec::percentParam(138, "trackingOpacity", "Tracking Opacity", 1.0);
	tracking.type = ParameterType::TrackingOpacity;
	p.push_back(tracking);
	p.push_back(ParameterSpec::floatParam(140, "flagged", "Flagged", 0.5, 0, 1).withFlags(HostFlag::NotAnimatable | HostFlag::Hidden | HostFlag::DontSave | HostFlag::NoEvaluateOnChange | HostFlag::NoUndo));
	p.push_back(ParameterSpec::floatParam(141, "disabled", "Disabled", 0.5, 0, 1).withFlags(HostFlags(HostFlag::Disabled)));
	p.push_back(ParameterSpec::floatParam(142, "stateless", "Stateless", 0.5, 0, 1).withFlags({}, AppFlag::NoState | AppFlag::PresetNoValue));
	p.push_back(ParameterSpec::floatParam(143, "debugOnly", "Debug Only", 0.5, 0, 1).withFlags({}, AppFlags(AppFlag::InDebugMode)));
	p.push_back(ParameterSpec::floatParam(144, "notOnResolve", "Not On Resolve", 0.5, 0, 1).withHost("resolve", HostOverride{true, std::nullopt}).withHost("nuke", HostOverride{false, "On Nuke"}));
	ParameterSpec precise = plain(145, "unranged", ParameterType::Float, Value(0.125));
	precise.increment = 0.01;
	precise.digits = 5;
	p.push_back(precise);
	return m;
}

void parametersSteps(Session& session)
{
	Instance& instance = session.instance();
	session.step("keyframes", [&](std::vector<std::string>&) {
		instance.setParam("amount", {1}, 0, true);
		instance.setParam("amount", {3}, 4, true);
		instance.instanceChanged("amount", 4);
	});
	session.step("effect writes every property", [&](std::vector<std::string>& lines) {
		Effect& effect = session.effect();
		EditScope scope(effect.services(), "baseline");
		ParameterService& params = effect.services().parameters();
		const auto done = [&lines](const char* what, const Error& e) { lines.push_back(std::string(what) + " " + (e.ok() ? "ok" : e.describe())); };
		done("set count", params.setCurrent(101, Value(9)));
		done("set rgba at 2", params.set(108, 2, Value(RGBA{0.1, 0.2, 0.3, 0.4})));
		done("set label", params.setLabel(103, "Turn <it>"));
		done("set hint", params.setHint(103, "Which way"));
		done("set flags", params.setFlags(105, HostFlags(HostFlag::Hidden)));
		done("set options", params.setOptions(111, {{"hard", "Harder"}, {"soft", "Softer"}, {"none", "None"}, {"new", "New"}}));
		done("set range", params.setRange(101, {-1}, {50}));
		done("set display range", params.setDisplayRange(100, {0}, {5}));
		done("set unknown", params.setCurrent(4444, Value(1)));
	});
	session.step("preset capture and apply", [&](std::vector<std::string>& lines) {
		Effect& effect = session.effect();
		Preset preset = effect.presets().capture("Captured", "look", PresetCaptureOptions{});
		preset.uuid = "BA5E0000-0000-0000-0000-00000000FFFF";
		preset.createdTime = "2026-12-24T00:00:00Z";
		std::istringstream xml(preset.serialize());
		for (std::string line; std::getline(xml, line);) {
			lines.push_back("preset " + quotedText(line));
		}
		Preset stored;
		const Error loaded = Preset::load(std::filesystem::path(baselineFolder()) / "Stored.fxpreset", stored);
		lines.push_back("load " + (loaded.ok() ? std::string("ok") : loaded.describe()));
		EditScope scope(effect.services(), "apply");
		const Error applied = effect.presets().apply(stored);
		lines.push_back("apply " + (applied.ok() ? std::string("ok") : applied.describe()));
	});
	session.step("preset apply past the tag boundary", [&](std::vector<std::string>& lines) {
		Effect& effect = session.effect();
		Preset stored;
		EditScope scope(effect.services(), "apply");
		Error error = Preset::load(std::filesystem::path(baselineFolder()) / "Stored.fxpreset", stored);
		if (error.ok()) {
			PresetApplyOptions options;
			options.ignoreTagBoundary = true;
			error = effect.presets().apply(stored, options);
		}
		lines.push_back("apply " + (error.ok() ? std::string("ok") : error.describe()));
	});
}

// ---- features -----------------------------------------------------------------------------------

class NotedTelemetry final : public TelemetrySink {
public:
	void log(std::string_view measurementId, std::string_view event, const std::map<std::string, Value>& parameters) override
	{
		std::string line = "telemetry " + std::string(measurementId) + " " + std::string(event);
		for (const auto& [key, value] : parameters) {
			line += " " + key + "=" + formatted(value);
		}
		Tap::shared().note(line);
	}
};

class FeaturesEffect : public Effect {
public:
	void loadExtensions(ExtensionSystem& system) override
	{
		system.load(std::make_unique<ToggleExtension>(220, "bypass", "Bypass", false));
		system.load(std::make_unique<CustomExtension>(221, "notes", "Notes", "none"));
	}
	Error onMigrate(unsigned from, unsigned to, Version version) override
	{
		Tap::shared().note("effect migrates " + std::to_string(from) + " to " + std::to_string(to) + " from " + version.toString());
		return Error::none();
	}
	Error onAnalyzeFrame(const ImageView& frame, Time time, long frameIndex, Bytes& record, bool& store) override
	{
		Tap::shared().note("effect analyzes " + std::to_string(frameIndex) + " @" + number(time) + " " + std::to_string(frame.desc.bounds.width()) + " wide");
		record = Bytes{static_cast<std::uint8_t>(frameIndex)};
		store = frameIndex != 2;
		return Error::none();
	}
	Error render(RenderContext& context) override { return drawOffset(context, context.snapshot.number(200)); }
};

class FeaturesFactory final : public EffectFactory {
public:
	explicit FeaturesFactory(EffectManifest m) : manifest_(std::move(m)) {}
	const EffectManifest& manifest() const override { return manifest_; }
	std::unique_ptr<Effect> create() override
	{
		TelemetrySinks::set(std::make_shared<NotedTelemetry>());
		return std::make_unique<Tapped<FeaturesEffect>>();
	}
	void augmentManifest(EffectManifest& manifest) override
	{
		manifest.parameters.push_back(ToggleExtension(220, "bypass", "Bypass", false).declaration());
		manifest.parameters.push_back(CustomExtension(221, "notes", "Notes", "none").declaration());
	}

private:
	EffectManifest manifest_;
};

EffectManifest featuresManifest()
{
	EffectManifest m = manifestFor("Features", 2);
	m.schemaVersion = 3;
	m.deprecatedMajors = {0};
	for (const char* property : {"debugMenu", "internationalize", "trackInstances", "regression", "physicsBake", "analysis", "scene", "channel"}) {
		m.properties[property] = Value(true);
	}
	m.properties["channelHeartbeat"] = Value(0);
	m.properties["googleanalytics"] = Value("BASELINE-1");
	m.parameters.push_back(ParameterSpec::floatParam(200, "amount", "Amount", 0.5, 0, 1).withTags({"look"}).withHint("How much."));
	m.parameters.push_back(ParameterSpec::menuParam(201, "mode", "Mode", {{"soft", "Soft"}, {"hard", "Hard"}}, 0).withTags({"look"}));
	ParameterSpec old = ParameterSpec::floatParam(202, "oldAmount", "Old Amount", 0.5, 0, 1);
	old.hostFlags = HostFlag::Hidden;
	old.appFlags = AppFlag::NoState;
	m.parameters.push_back(old);
	ParameterSpec presets = ParameterSpec::menuParam(203, "presets", "Presets", {}, 0);
	presets.type = ParameterType::Presets;
	presets.tags = {"look"};
	m.parameters.push_back(presets);
	m.parameters.push_back(plain(204, "analyze", ParameterType::Analyzer));
	m.parameters.push_back(ParameterSpec::floatParam(205, "debugOnly", "Debug Only", 0.5, 0, 1).withFlags({}, AppFlags(AppFlag::InDebugMode)));
	ManifestPreset warm;
	warm.name = "Warm";
	warm.tag = "look";
	warm.values["amount"] = Value(0.9);
	warm.values["mode"] = Value("hard");
	warm.tags["mode"] = {"look", "warm"};
	warm.meta["amount"]["source"] = Value("warm");
	m.presets.push_back(warm);
	Migration rename;
	rename.fromSchemaVersion = 1;
	rename.renames["oldAmount"] = "amount";
	m.migrations.push_back(rename);
	m.about.mainText = "Baseline";
	AboutEntry dialog;
	dialog.kind = AboutEntry::Kind::Dialog;
	dialog.label = "Credits";
	dialog.dialogText = "Made with OfxGrip";
	m.about.entries.push_back(dialog);
	return m;
}

void pick(Session& session, const std::string& menu, const std::string& row)
{
	const std::vector<std::string> rows = session.instance().param(menu)->props().getStrings(kOfxParamPropChoiceOption);
	for (std::size_t i = 0; i < rows.size(); ++i) {
		if (rows[i].find(row) != std::string::npos) {
			session.edit(menu, std::vector<double>{static_cast<double>(i)});
			return;
		}
	}
	session.record().section("pick " + menu + " " + row, {"no such row"});
}

void featuresSteps(Session& session)
{
	pick(session, "presets", "Warm");
	pick(session, "presets", "Stored");
	pick(session, kAboutMenuParameterKey, "Credits");
	session.edit(kDebugMenuParameterKey, std::vector<double>{1});
	session.edit(kDebugMenuParameterKey, std::vector<double>{2});
	session.step("a sibling comes and goes", [&](std::vector<std::string>& lines) {
		std::unique_ptr<Instance> sibling = session.instance().host().createInstance(kOfxImageEffectContextFilter, Project{});
		lines.push_back("siblings " + std::to_string(session.effect().instanceTracker()->siblingCount()));
		sibling.reset();
		lines.push_back("siblings " + std::to_string(session.effect().instanceTracker()->siblingCount()));
	});
	session.step("a project from schema 1", [&](std::vector<std::string>& lines) {
		auto& host = session.instance().host();
		std::unique_ptr<Instance> writer = host.createInstance(kOfxImageEffectContextFilter, Project{});
		auto* writing = static_cast<Effect*>(writer->props().getPointer(kOfxPropInstanceData));
		const Error stored = writing->services().persistence().store(VersioningExtension::kPersistenceKey, VersioningExtension::encode(StoredVersion{1, Version{1, 0, 0}}));
		lines.push_back("store " + (stored.ok() ? std::string("ok") : stored.describe()));
		writer->syncPrivateData();
		const std::string state = stringValue(*writer, kInstanceStateParameterKey);
		writer.reset();
		Tap::shared().note("the older project opens");
		std::unique_ptr<Instance> older = host.createInstance(kOfxImageEffectContextFilter, Project{}, {}, [&state](minihost::ParamSet& params) {
			params.find(kInstanceStateParameterKey)->setStringValue(state);
			params.find("oldAmount")->setNumericValue({0.25});
		});
		lines.push_back("amount " + number(numericValue(*older, "amount")[0]));
	});
	session.step("physics bake", [&](std::vector<std::string>&) {
		SimulationStore& store = session.effect().physicsBakeExtension()->store();
		store.invalidateIfSignatureChanged("bodies 1");
		store.setTransforms(4, {{"box", Float4x4::translation({1, 2, 3})}});
	});
	session.step("regression", [&](std::vector<std::string>& lines) {
		for (const auto& report : session.effect().regressionExtension()->reports()) {
			lines.push_back("report " + quotedText(report.check + ": " + report.message));
		}
	});
}

// ---- observers and answers ----------------------------------------------------------------------

/*! Changes, answers, and refuses parameter traffic, and answers the geometry actions. */
class Meddler final : public Extension {
public:
	std::string name() const override { return "Meddler"; }
	std::vector<EventId> interests() const override
	{
		return {EventId::ApiGetValue, EventId::ApiSetValuePre, EventId::ApiSetLabelPre, EventId::ApiGetLabel, EventId::ApiSetRangePre, EventId::RegionsOfInterest, EventId::BuildSnapshot};
	}
	int priority(EventId id) const override { return id == EventId::ApiGetValue ? kPriorityLast : kPriorityFirst; }
	void handle(Event& event) override
	{
		if (auto* snapshot = dynamic_cast<SnapshotEvent*>(&event)) {
			snapshot->builder.setExtra("meddler", Bytes{42});
			return;
		}
		if (auto* region = dynamic_cast<RegionEvent*>(&event)) {
			region->regions["Source"] = {0, 0, 5, 5};
			region->handled = true;
			return;
		}
		auto* api = dynamic_cast<ApiEvent*>(&event);
		if (api == nullptr) {
			return;
		}
		const std::string text = api->value.is<std::string>() ? api->value.as<std::string>() : std::string();
		if (event.id == EventId::ApiGetValue && api->parameter == 301) {
			api->value = Value(0.625);
		} else if (event.id == EventId::ApiSetValuePre && text == "refuse") {
			event.error = Error::make(ErrorCode::Value, "refused");
		} else if (event.id == EventId::ApiSetValuePre && text == "swallow") {
			event.result = Value("swallowed");
		} else if (event.id == EventId::ApiSetValuePre && api->parameter == 300) {
			api->value = Value(api->value.toDouble() * 2);
		} else if (event.id == EventId::ApiSetLabelPre) {
			api->label += " (meddled)";
		} else if (event.id == EventId::ApiGetLabel) {
			api->label = "read " + api->label;
		} else if (event.id == EventId::ApiSetRangePre && !api->display) {
			api->maximum = {4.0};
		}
	}
};

class AnswersEffect : public Effect {
public:
	void loadExtensions(ExtensionSystem& system) override
	{
		system.load(std::make_unique<Meddler>());
		system.load(std::make_unique<Meddler>());
	}
	Error onCreate() override
	{
		Tap::shared().note("effect creates");
		return Error::none();
	}
	Error onBuildSnapshot(RenderSnapshotBuilder& builder, const RenderInfo&) override
	{
		Tap::shared().note("effect builds a snapshot");
		builder.setExtra("effect", Bytes{7});
		return Error::none();
	}
	Error onRegionOfDefinition(const RegionArgs&, const RenderSnapshot&, RectD& region, bool& handled) override
	{
		Tap::shared().note("effect answers the region of definition");
		region = {0, 0, 16, 9};
		handled = true;
		return Error::none();
	}
	Error onFramesNeeded(Time time, const RenderSnapshot&, std::map<std::string, std::vector<FrameRange>>& frames, bool& handled) override
	{
		frames["Source"] = {{time - 1, time + 1}};
		handled = true;
		return Error::none();
	}
	Error onIsIdentity(const IsIdentityArgs&, const RenderSnapshot& snapshot, std::string& clip, Time& time, bool& identity) override
	{
		identity = snapshot.boolean(303);
		clip = "Source";
		time += 1;
		return Error::none();
	}
	Error onClipPreferences(ClipPreferences& preferences, bool& handled) override
	{
		preferences.frameRate = 50.0;
		preferences.premultiplication = Premultiplication::Unpremultiplied;
		preferences.continuousSamples = true;
		preferences.frameVarying = true;
		handled = true;
		return Error::none();
	}
	Error onBeginSequenceRender(const SequenceRenderArgs&) override
	{
		Tap::shared().note("effect begins a sequence");
		return Error::none();
	}
	Error onEndSequenceRender(const SequenceRenderArgs&) override
	{
		Tap::shared().note("effect ends a sequence");
		return Error::none();
	}
	std::unique_ptr<OverlayControl> createOverlay(OverlayParameters& parameters) override
	{
		auto control = std::make_unique<OverlayControl>(parameters);
		control->addParts(circleParts(OverlayShapeOption::Body | OverlayShapeOption::RadiusHandle, 1, 304, 305));
		return control;
	}
	Error render(RenderContext& context) override
	{
		noteSnapshot(context);
		const InputImage* earlier = context.inputAt("Source", context.args.time - 1);
		Tap::shared().note(std::string("effect reads the earlier frame: ") + (earlier != nullptr ? "yes" : "no"));
		return drawOffset(context, context.snapshot.number(300) * 0.1);
	}
};

EffectManifest answersManifest()
{
	EffectManifest m = manifestFor("Answers", 3);
	m.clips = {ClipSpec{"Source", "Source", false, false, true, {Components::RGBA}}};
	m.capabilities.colorManagement = true;
	m.properties["overlay"] = Value(true);
	m.properties["manageMeta"] = Value(false);
	m.properties["manageVisibility"] = Value(false);
	m.parameters.push_back(ParameterSpec::floatParam(300, "doubled", "Doubled", 0.5, 0, 10));
	m.parameters.push_back(ParameterSpec::floatParam(301, "replaced", "Replaced", 0.5, 0, 1));
	m.parameters.push_back(ParameterSpec::stringParam(302, "guarded", "Guarded", "start"));
	m.parameters.push_back(ParameterSpec::boolParam(303, "identity", "Identity", false));
	m.parameters.push_back(ParameterSpec::pointParam(304, "center", "Center", {8, 4}));
	m.parameters.push_back(ParameterSpec::floatParam(305, "radius", "Radius", 3, 0, 100));
	return m;
}

void answersSteps(Session& session)
{
	Instance& instance = session.instance();
	session.step("observers change, answer, and refuse writes", [&](std::vector<std::string>& lines) {
		Effect& effect = session.effect();
		EditScope scope(effect.services(), "observed");
		ParameterService& params = effect.services().parameters();
		const auto done = [&lines](const char* what, const Error& e) { lines.push_back(std::string(what) + " " + (e.ok() ? "ok" : e.describe())); };
		done("doubled", params.setCurrent(300, Value(1.0)));
		done("refused", params.setCurrent(302, Value("refuse")));
		done("swallowed", params.setCurrent(302, Value("swallow")));
		done("accepted", params.setCurrent(302, Value("accept")));
		done("label", params.setLabel(300, "Label"));
		done("range", params.setRange(300, {0}, {9}));
		Value value;
		done("read", params.getCurrent(301, value));
		lines.push_back("reads " + formatted(value));
		std::string label;
		done("read label", params.getLabel(300, label));
		lines.push_back("reads " + quotedText(label));
	});
	RenderRequest request;
	request.time = 1;
	session.render("while identity", request);
	session.edit("identity", std::vector<double>{0});
	if (!instance.hasOverlay()) {
		session.record().section("overlay", {"none"});
		return;
	}
	if (instance.overlayVersion() != 2) {
		// The older interact draws with OpenGL, which needs the host's context.
		session.record().section("overlay", {"version " + std::to_string(instance.overlayVersion())});
		return;
	}
	const auto draw = [&](std::vector<std::string>& lines) {
		lines.push_back("draw " + std::to_string(instance.overlayDraw()));
		for (const DrawCall& call : instance.drawCalls()) {
			std::string line = "draw call " + call.op;
			for (std::size_t i = 0; i < call.points.size() && i < 4; ++i) {
				line += " (" + number(call.points[i].x) + " " + number(call.points[i].y) + ")";
			}
			lines.push_back(line + " of " + std::to_string(call.points.size()) + (call.text.empty() ? "" : " " + quotedText(call.text)));
		}
	};
	session.step("overlay draw", draw);
	session.step("overlay drag", [&](std::vector<std::string>& lines) {
		const std::vector<double> center = numericValue(instance, "center");
		lines.push_back("focus " + std::to_string(instance.overlayGainFocus()));
		lines.push_back("down " + std::to_string(instance.overlayPenDown({center[0], center[1]})));
		lines.push_back("motion " + std::to_string(instance.overlayPenMotion({center[0] + 2, center[1] + 1})));
		lines.push_back("up " + std::to_string(instance.overlayPenUp({center[0] + 2, center[1] + 1})));
		lines.push_back("focus " + std::to_string(instance.overlayLoseFocus()));
		draw(lines);
	});
}

// ---- licensing ----------------------------------------------------------------------------------

class LevelEffect : public Effect {
public:
	Error render(RenderContext& context) override
	{
		Tap::shared().note("license " + std::to_string(static_cast<int>(context.snapshot.license())));
		return drawOffset(context, 0.1);
	}
};

EffectManifest licensedManifest(const std::string& name, unsigned uuid, const char* status)
{
	EffectManifest m = manifestFor(name, uuid);
	m.properties["debugMenu"] = Value(true);
	m.parameters.push_back(ParameterSpec::floatParam(400, "level", "Level", 0.5, 0, 1));
	m.licensing.provider = "static";
	m.licensing.settings["status"] = Value(status);
	m.licensing.licensedVersion = "*";
	m.licensing.watermarkTrial = true;
	return m;
}

// ---- kernel, Space, inference, tracker ----------------------------------------------------------

ParticleSetup fountain()
{
	ParticleSetup setup;
	setup.configuration.birthRate = 40;
	setup.configuration.lifeSpan = 3;
	setup.configuration.velocity = 0.3f;
	setup.configuration.spreadingAngle = 1.2f;
	setup.configuration.size = 0.2f;
	setup.configuration.color = {1, 0.2f, 0.1f, 1};
	setup.configuration.seed = 3;
	return setup;
}

class FountainEffect : public SpaceEffect {
public:
	Error buildParticles(const RenderContext& context, const SceneSnapshot&, std::vector<ParticleSprite>& out) override
	{
		// The session renders frame 1, so the fountain starts two seconds before frame 0.
		emitter().appendSpritesAt(fountain(), renderSeconds(context) + 2, Float4x4::translation({0, -0.3f, 0.3f}), out);
		return Error::none();
	}
};

/*! Scales the colors of its input by `strength`, or fills with `level`. */
class Dimmer final : public InferenceBackend {
public:
	bool isReady() const noexcept override { return true; }
	std::string identifier() const override { return "dimmer"; }
	Error run(const InferenceRequest& request, InferenceResult& result) override
	{
		const auto image = request.inputs.find("image");
		ImageDesc desc;
		desc.bounds = {0, 0, 16, 9};
		if (image != request.inputs.end()) {
			desc = image->second.image->desc();
		}
		desc.regionOfDefinition = desc.bounds;
		desc.depth = BitDepth::Float;
		desc.components = Components::RGBA;
		const auto parameter = request.parameters.find("strength");
		const float strength = parameter != request.parameters.end() ? static_cast<float>(parameter->second.toDouble(1)) : 0.25f;
		auto out = std::make_shared<ImageBuffer>(desc);
		for (int y = desc.bounds.y1; y < desc.bounds.y2; ++y) {
			for (int x = desc.bounds.x1; x < desc.bounds.x2; ++x) {
				for (std::size_t c = 0; c < 4; ++c) {
					const float value = image != request.inputs.end() ? readComponent(image->second.image->view().pixel(x, y), image->second.image->desc().depth, c) : 1.0f;
					writeComponent(out->view().pixel(x, y), BitDepth::Float, c, c == 3 ? 1.0f : value * strength);
				}
			}
		}
		result.outputs["image"] = InferenceItem(InferenceImage(std::move(out)));
		return Error::none();
	}
};

class DimEffect : public InferenceEffect {
public:
	DimEffect() { setInferenceBackend(std::make_shared<Dimmer>()); }
	std::map<std::string, Value> inferenceParameters(const RenderSnapshot& snapshot) const override { return {{"strength", Value(snapshot.number(500, 1.0))}}; }
};

class DimGenerator : public InferenceGenerator {
public:
	DimGenerator() { setInferenceBackend(std::make_shared<Dimmer>()); }
	std::map<std::string, InferenceItem> generatorInputs(const RenderSnapshot&) const override { return {{"level", InferenceItem(Value(0.5))}}; }
};

class WaitingClipEffect : public InferenceVideoEffect {
public:
	WaitingClipEffect() { setInferenceBackend(std::make_shared<Dimmer>()); }
};

/*! Moves the box right by 0.125 each frame. */
class StepEngine final : public TrackerEngine {
public:
	std::optional<TrackerSample> start(const TrackerFrame&, const RectD& region, bool) override
	{
		box_ = region;
		return TrackerSample{region, 0, 1};
	}
	std::optional<TrackerSample> track(const TrackerFrame&) override
	{
		box_ = {box_.x1 + 0.125, box_.y1, box_.x2 + 0.125, box_.y2};
		return TrackerSample{box_, 0, 0.5f};
	}
	void reset() override {}

private:
	RectD box_;
};

EffectManifest trackerManifest()
{
	EffectManifest m = manifestFor("Tracker", 9);
	m.parameters.push_back(plain(600, "analyze", ParameterType::Analyzer));
	ObjectTrackerData data;
	data.initialBox = {0.25, 0.25, 0.5, 0.75};
	data.centerParameter = 602;
	m.parameters.push_back(ParameterSpec::trackerParam(601, "tracker", "Tracker", data.toText()));
	m.parameters.push_back(ParameterSpec::pointParam(602, "center", "Center", {0, 0}));
	return m;
}

template <typename E>
std::unique_ptr<EffectFactory> factoryFor(EffectManifest manifest)
{
	return std::make_unique<EffectFactoryFor<Tapped<E>>>(std::move(manifest));
}

}  // namespace

const std::vector<BaselinePlugin>& baselinePlugins()
{
	static const std::vector<BaselinePlugin> plugins = [] {
		std::vector<BaselinePlugin> out;
		const auto add = [&out](std::string name, std::function<std::unique_ptr<EffectFactory>()> make) -> BaselinePlugin& {
			BaselinePlugin plugin;
			plugin.name = std::move(name);
			plugin.make = std::move(make);
			out.push_back(std::move(plugin));
			return out.back();
		};
		BaselinePlugin& parameters = add("Parameters", [] { return factoryFor<ParametersEffect>(parametersManifest()); });
		parameters.unedited = {"randomReroll"};
		parameters.steps = parametersSteps;
		parameters.depths = {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half};
		BaselinePlugin& features = add("Features", [] { return std::make_unique<FeaturesFactory>(featuresManifest()); });
		features.language = "de";
		features.unedited = {"presets"};
		features.steps = featuresSteps;
		add("Answers", [] { return factoryFor<AnswersEffect>(answersManifest()); }).steps = answersSteps;
		const auto addLicensed = [&add](const std::string& name, unsigned number, const char* status) {
			BaselinePlugin& licensed = add(name, [name, number, status] { return factoryFor<LevelEffect>(licensedManifest(name, number, status)); });
			licensed.depths = {BitDepth::UInt8};
			licensed.width = 48;
			licensed.height = 27;
		};
		addLicensed("Unlicensed", 4, "unlicensed");
		addLicensed("Trial", 5, "trial");
		addLicensed("Licensed", 6, "licensed");
		BaselinePlugin& kernel = add("Kernel", [] {
			EffectManifest m = manifestFor("Kernel", 7);
			m.capabilities.colorManagement = true;
			return std::make_unique<KernelEffectFactoryFor<Tapped<KernelEffect>>>(m, std::vector<KernelRecord>{kernelRecordFor(OFXGRIP_KERNEL(GripBlur))});
		});
		kernel.machineDecidesGpu = true;
		BaselinePlugin& space = add("Space", [] { return std::make_unique<SpaceEffectFactoryFor<Tapped<FountainEffect>>>(manifestFor("Space", 8), 10, 2); });
		space.machineDecidesGpu = true;
		space.width = 32;
		space.height = 18;
		add("Tracker", [] {
			setTrackerEngineFactory([](TrackerLevel) -> std::unique_ptr<TrackerEngine> { return std::make_unique<StepEngine>(); });
			return factoryFor<LevelEffect>(trackerManifest());
		});
		add("Inference", [] {
			EffectManifest m = manifestFor("Inference", 10);
			m.parameters.push_back(ParameterSpec::floatParam(500, "strength", "Strength", 0.5, 0, 1));
			return factoryFor<DimEffect>(m);
		}).depths = {BitDepth::UInt8, BitDepth::Half};
		add("InferenceGenerator", [] { return factoryFor<DimGenerator>(manifestFor("InferenceGenerator", 11, EffectKind::Generator)); }).context = kOfxImageEffectContextGenerator;
		add("InferenceVideo", [] { return factoryFor<WaitingClipEffect>(manifestFor("InferenceVideo", 12)); });
		add("Transition", [] {
			EffectManifest m = manifestFor("Transition", 13, EffectKind::Transition);
			m.parameters.push_back(ParameterSpec::floatParam(700, "softness", "Softness", 0.5, 0, 1));
			return factoryFor<LevelEffect>(m);
		}).context = kOfxImageEffectContextTransition;
		return out;
	}();
	return plugins;
}

}  // namespace ofxgrip::baseline
