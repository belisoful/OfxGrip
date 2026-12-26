// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  HostDump.cpp
	@brief The probe plug-in: records what a host really does, for the quirks registry.

	HostDump is a pass-through filter. At load it logs the host profile (identity, suites,
	capabilities, active quirks, and the extension properties the host rejected). On every
	instance it logs the instance properties, every action it receives with its arguments, every
	parameter change by name, and the image layout of each render. The log lands in the OfxGrip
	log directory, which on macOS is `~/Library/Logs/OfxGrip/com.belisoful.ofxgrip.hostdump.log`.
	Registry step 1 of the verification plan runs this plug-in on Resolve 21.1.1 free.

	Every logged action records `main=1` when it arrives on the host's main thread. The "Open window
	probe" button opens a native panel and window (`WindowProbe.hpp`) for the window design.
*/
#include <ofxgrip/adapters/fxgrip/Plugin.hpp>

#if defined(OFXGRIP_HAS_METAL)
#include <ofxgrip/gpu/MetalBackend.hpp>
#endif
#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/ofx/api/ResolveExtensions.hpp>
#include <ofxgrip/ofx/effect/InstanceStateCodec.hpp>
#include <ofxgrip/ofx/effect/ProjectScale.hpp>

#include "ofxImageEffect.h"

#include "WindowProbe.hpp"

#include <map>
#include <mutex>
#include <sstream>

namespace {

using namespace ofxgrip;
using namespace ofxgrip::fxgrip;

enum : ParameterId {
	kProbeDouble = 100,
	kProbeDoubleRanged = 101,
	kProbeInt = 102,
	kProbeIntRanged = 103,
	kProbeBool = 104,
	kProbeChoice = 105,
	kProbeString = 106,
	kProbePoint = 107,
	kProbeColor = 108,
	kProbeButton = 109,
	kProbeGroup = 110,
	kProbeChild = 111,
	kProbeStatus = 112,
	kProbeWindow = 113,
};

/*! The thread tag every action line carries. */
const char* mainTag()
{
	return hostdump::isMainThread() ? " main=1" : " main=0";
}

EffectManifest makeManifest()
{
	EffectManifest m;
	m.identity.ofxId = "com.belisoful.ofxgrip.hostdump";
	m.identity.uuid = "B1C2D3E4-F5A6-4B7C-8D9E-0F1A2B3C4D5E";
	m.identity.name = "OfxGrip Host Dump";
	m.identity.shortName = "Host Dump";
	m.identity.grouping = "OfxGrip";
	m.identity.description = "Records the host's capabilities and behavior to the OfxGrip log. Passes the image through.";
	m.identity.kind = EffectKind::Filter;
	m.identity.extraContexts = {EffectKind::General, EffectKind::Generator};
	m.version = Version{1, 10, 1};
	m.capabilities.depths = {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float};
	// The probe declares colour management, so a host that offers it names each clip's
	// colourspace and the render line records the name (Q-RESOLVE-028).
	m.capabilities.colorManagement = true;
#if defined(OFXGRIP_HAS_METAL)
	m.capabilities.metalRender = true;
#endif
	m.properties["overlay"] = Value(true);
	// The probe joins the instance channel, so a companion script can wake it on the Fusion page.
	m.properties["channel"] = Value(true);
	// Source reads its neighbors; the optional Probe clip, left unconnected, shows whether the
	// host states a frame range for it (Q-RESOLVE-037).
	m.clips = {ClipSpec{"Source", "Source", false, false, true, {Components::RGBA}},
	           ClipSpec{"Probe", "Probe", true, false, false, {Components::RGBA}}};

	// One of each kind, with and without ranges, so Q-RESOLVE-004 and Q-RESOLVE-015 can be read
	// back from the instance.
	ParameterSpec unranged;
	unranged.id = kProbeDouble;
	unranged.key = "probeDouble";
	unranged.type = ParameterType::Float;
	unranged.label = "Probe double (no range)";
	unranged.defaultValue = 0.5;
	m.parameters.push_back(unranged);
	m.parameters.push_back(ParameterSpec::floatParam(kProbeDoubleRanged, "probeDoubleRanged", "Probe double (ranged)", 0.5, -1000.0, 1000.0));
	ParameterSpec unrangedInt;
	unrangedInt.id = kProbeInt;
	unrangedInt.key = "probeInt";
	unrangedInt.type = ParameterType::Int;
	unrangedInt.label = "Probe int (no range)";
	unrangedInt.defaultValue = 5;
	m.parameters.push_back(unrangedInt);
	m.parameters.push_back(ParameterSpec::intParam(kProbeIntRanged, "probeIntRanged", "Probe int (ranged)", 5, -1000, 1000));
	m.parameters.push_back(ParameterSpec::boolParam(kProbeBool, "probeBool", "Probe bool", false));
	m.parameters.push_back(ParameterSpec::menuParam(kProbeChoice, "probeChoice", "Probe choice", {{"a", "Option A"}, {"b", "Option B"}, {"c", "Option C"}}, 1));
	m.parameters.push_back(ParameterSpec::stringParam(kProbeString, "probeString", "Probe string", "hello"));
	m.parameters.push_back(ParameterSpec::pointParam(kProbePoint, "probePoint", "Probe point", {0.5, 0.5}));
	m.parameters.push_back(ParameterSpec::rgbaParam(kProbeColor, "probeColor", "Probe color", {1.0, 0.5, 0.25, 1.0}));
	m.parameters.push_back(ParameterSpec::buttonParam(kProbeButton, "probeButton", "Dump instance now", "dump"));
	m.parameters.push_back(ParameterSpec::buttonParam(kProbeWindow, "probeWindow", "Open window probe", "window"));
	m.parameters.push_back(ParameterSpec::groupParam(kProbeGroup, "probeGroup", "Probe group", {ParameterSpec::floatParam(kProbeChild, "probeChild", "Probe child", 0.0, 0.0, 1.0)}));
	ParameterSpec status = ParameterSpec::stringParam(kProbeStatus, "probeStatus", "Status", "not yet dumped");
	status.hostFlags = HostFlag::Disabled | HostFlag::NotAnimatable;
	status.type = ParameterType::Status;
	m.parameters.push_back(status);
	return m;
}

/*! The overlay probe: a handle on the probe point and a readout of the interact arguments the
    host passes (Q-RESOLVE-023, Q-OFX-ANY-006, Q-OFX-ANY-012), logged once per distinct value. */
class ProbeOverlay final : public OverlayControl {
public:
	ProbeOverlay(OverlayParameters& parameters, LogService& log) : OverlayControl(parameters), log_(log)
	{
		addPart(std::make_unique<PointHandlePart>(1, kProbePoint));
		auto hud = std::make_unique<HudPart>(2, "");
		hud->textProvider = [](const OverlayGeometry& g) {
			return "OfxGrip probe: pixelScale " + std::to_string(g.pixelScale.x) + "," + std::to_string(g.pixelScale.y) + " ratio " + std::to_string(g.screenPixelRatio);
		};
		addPart(std::move(hud));
	}
	void drawBackground(DrawKit&, const OverlayGeometry& g) override
	{
		const std::string line = "overlay draw pixelScale=" + std::to_string(g.pixelScale.x) + "," + std::to_string(g.pixelScale.y) + " screenPixelRatio=" + std::to_string(g.screenPixelRatio) + " image=" + std::to_string(g.imageBounds.x1) + ","
		                         + std::to_string(g.imageBounds.y1) + "," + std::to_string(g.imageBounds.x2) + "," + std::to_string(g.imageBounds.y2) + " time=" + std::to_string(g.time) + mainTag();
		if (line != lastLine_) {
			log_.info(line);
			lastLine_ = line;
		}
	}

private:
	LogService& log_;
	std::string lastLine_;
};

class HostDumpEffect final : public Effect {
public:
	std::unique_ptr<OverlayControl> createOverlay(OverlayParameters& parameters) override { return std::make_unique<ProbeOverlay>(parameters, services().log()); }

	~HostDumpEffect() override
	{
		if (windowProbe_ != nullptr) {
			hostdump::windowProbeDestroy(windowProbe_);
		}
	}

	Error onCreate() override
	{
		dumpInstance("create");
		destroyLog_ = bus().subscribe(EventId::DestroyInstance, 0, [this](Event&) {
			services().log().info(std::string("destroyInstance") + mainTag() + " windowProbe=" + (windowProbe_ != nullptr ? "open" : "none"));
		});
		syncLog_ = bus().subscribe(EventId::SyncPrivateData, 0, [this](Event&) { services().log().info("syncPrivateData" + stateSummary() + mainTag()); });
		return Error::none();
	}

	Error onInstanceChanged(const ChangeEvent& change) override
	{
		std::ostringstream out;
		out << "instanceChanged name=" << change.name << " id=" << change.parameter << " time=" << change.time << " reason=" << static_cast<int>(change.reason)
		    << " scale=" << change.renderScale.x << "," << change.renderScale.y << " phase=" << toString(services().phase()) << mainTag();
		if (change.parameter != kParameterIdNone) {
			Value value;
			if (services().parameters().get(change.parameter, change.time, value).ok()) {
				out << " value=" << value.toString();
			}
			HostFlags flags;
			if (services().parameters().getFlags(change.parameter, flags).ok()) {
				out << " hidden=" << flags.has(HostFlag::Hidden) << " disabled=" << flags.has(HostFlag::Disabled);
			}
		}
		services().log().info(out.str());
		return Error::none();
	}

	Error onParameterClicked(ParameterId id) override
	{
		if (id == kProbeButton) {
			dumpInstance("button");
			services().parameters().setCurrent(kProbeStatus, Value("dumped; see the OfxGrip log"));
		} else if (id == kProbeWindow) {
			openWindowProbe();
		}
		return Error::none();
	}

	Error onFramesNeeded(Time time, const RenderSnapshot&, std::map<std::string, std::vector<FrameRange>>& frames, bool& handled) override
	{
		frames["Source"] = {{time - 1, time + 1}};
		frames["Probe"] = {{time, time}};
		handled = true;
		ofxServices().logOnce("framesNeeded asks Source for t-1..t+1 and Probe for t; first at time " + std::to_string(time) + mainTag());
		return Error::none();
	}

	Error onIsIdentity(const IsIdentityArgs& args, const RenderSnapshot&, std::string&, Time&, bool& identity) override
	{
		std::ostringstream out;
		out << "isIdentity time=" << args.time << " scale=" << args.renderScale.x << "," << args.renderScale.y << " window=" << args.renderWindow.x1 << "," << args.renderWindow.y1 << ","
		    << args.renderWindow.x2 << "," << args.renderWindow.y2 << " field=" << toString(args.field) << mainTag();
		services().log().info(out.str());
		identity = false;
		return Error::none();
	}

	Error render(RenderContext& context) override
	{
		std::ostringstream out;
		const ImageView& o = context.output;
		out << "render time=" << context.args.time << " scale=" << context.args.renderScale.x << "," << context.args.renderScale.y << " window=" << context.args.renderWindow.x1 << ","
		    << context.args.renderWindow.y1 << "," << context.args.renderWindow.x2 << "," << context.args.renderWindow.y2 << " field=" << toString(context.args.field)
		    << " draft=" << context.args.draft << " interactive=" << context.args.interactive << " sequential=" << context.args.sequentialStatus << " gpu=" << toString(context.args.gpu)
		    << " openGL=" << context.args.openGLEnabled << " srcFrame=" << context.args.resolveSourceFrame << " page=" << context.snapshot.info().resolvePage
		    << " colourspace=" << (context.snapshot.info().colourspace.empty() ? "<none>" : context.snapshot.info().colourspace) << " | output bounds=" << o.desc.bounds.x1 << "," << o.desc.bounds.y1 << "," << o.desc.bounds.x2 << "," << o.desc.bounds.y2 << " rod=" << o.desc.regionOfDefinition.x1 << ","
		    << o.desc.regionOfDefinition.y1 << "," << o.desc.regionOfDefinition.x2 << "," << o.desc.regionOfDefinition.y2 << " depth=" << toString(o.desc.depth)
		    << " components=" << toString(o.desc.components) << " par=" << o.desc.pixelAspect << " rowBytes=" << o.rowBytes << " premult=" << static_cast<int>(o.desc.premultiplication) << mainTag();
		for (const InputImage& input : context.inputs) {
			out << " | input " << input.clip << " connected=" << input.connected;
			if (input.connected) {
				out << " bounds=" << input.view.desc.bounds.x1 << "," << input.view.desc.bounds.y1 << "," << input.view.desc.bounds.x2 << "," << input.view.desc.bounds.y2
				    << " depth=" << toString(input.view.desc.depth) << " rowBytes=" << input.view.rowBytes;
			}
		}
		if (const InputImage* earlier = context.inputAt("Source", context.args.time - 1)) {
			const RectI& b = earlier->isGpu() ? earlier->gpu.desc.bounds : earlier->view.desc.bounds;
			out << " | earlier time=" << earlier->time << " gpu=" << earlier->isGpu() << " bounds=" << b.x1 << "," << b.y1 << "," << b.x2 << "," << b.y2;
		} else {
			out << " | earlier=<none>";
		}
		const RenderInfo& info = context.snapshot.info();
		out << " | projectSize=" << info.projectSize.x << "x" << info.projectSize.y << " projectOffset=" << info.projectOffset.x << "," << info.projectOffset.y;
		const std::vector<double> extent = ofxServices().instanceProperties().getDoubles(kOfxImageEffectPropProjectExtent);
		out << " projectExtent=" << (extent.size() == 2 ? std::to_string(extent[0]) + "x" + std::to_string(extent[1]) : std::string("<missing>"));
		out << " | effectDuration=" << info.effectDuration;
		for (const ClipTiming& timing : context.snapshot.info().clips) {
			out << " | timing " << timing.name << " connected=" << timing.connected << " range=" << timing.first << ".." << timing.last << " rate=" << timing.frameRate
			    << " unmapped=" << timing.unmappedFirst << ".." << timing.unmappedLast << " unmappedRate=" << timing.unmappedFrameRate << " fieldOrder=" << toString(timing.fieldOrder);
		}
		// The first render, and each render whose colourspace, project size, or render scale
		// differs from the last one (Q-RESOLVE-028, Q-RESOLVE-041).
		std::ostringstream signature;
		signature << info.colourspace << '|' << hostdump::isMainThread() << '|' << info.projectSize.x << 'x' << info.projectSize.y << '|' << info.renderScale.x << ',' << info.renderScale.y;
		bool report = false;
		{
			std::lock_guard<std::mutex> lock(renderLogMutex_);
			report = !renderLogged_ || signature.str() != lastSignature_;
			renderLogged_ = true;
			lastSignature_ = signature.str();
		}
		if (report) {
			out << " | state" << stateSummary();
			services().log().info(out.str());
		} else {
			services().log().debug(out.str());
		}
		if (context.outputIsGpu()) {
			return renderGpu(context);
		}
		const InputImage* source = context.source();
		if (source != nullptr && source->connected && source->view.desc.depth == o.desc.depth && source->view.desc.components == o.desc.components) {
			return context.forEachBand([&](const RectI& band) { o.subView(band).copyFrom(source->view); });
		}
		o.clear();
		return Error::none();
	}

private:
	/*! The parameter set's needs-syncing property, the blobs in memory, and the length of the
	    state the host holds (Q-RESOLVE-041). */
	static std::string referenceText(const Bytes& data)
	{
		ByteReader reader(data);
		Point2D size;
		if (!reader.f64(size.x) || !reader.f64(size.y)) {
			return "unreadable";
		}
		std::ostringstream out;
		out << size.x << "x" << size.y;
		return out.str();
	}

	std::string stateSummary()
	{
		std::ostringstream out;
		const PropertySet set = ofxServices().paramSetProperties();
		const std::optional<int> needsSyncing = set.valid() ? set.getInt(kOfxPropParamSetNeedsSyncing) : std::nullopt;
		out << " needsSyncing=" << (needsSyncing ? std::to_string(*needsSyncing) : std::string("<missing>")) << " blobs=";
		for (const std::string& key : services().persistence().keys()) {
			out << key << ';';
		}
		Value stored;
		if (services().parameters().getCurrent(kParameterIdInstanceState, stored).ok() && stored.is<std::string>()) {
			out << " storedLength=" << stored.as<std::string>().size();
		}
		// Q-RESOLVE-042: the size the instance holds, and the one in the host's copy of the state.
		Bytes held;
		std::map<std::string, Bytes> hostBlobs;
		const bool readable = stored.is<std::string>() && decodeInstanceState(stored.as<std::string>(), hostBlobs);
		const auto hostHeld = hostBlobs.find(std::string(ProjectScale::kStateKey));
		out << " reference=" << (services().persistence().load(ProjectScale::kStateKey, held).ok() ? referenceText(held) : "none") << " hostReference=" << (readable && hostHeld != hostBlobs.end() ? referenceText(hostHeld->second) : "none");
		return out.str();
	}

	/*! Opens the window probe, creating it on first use. Its write hook sets probeDouble inside an
	    edit block from the panel, outside any action. */
	void openWindowProbe()
	{
		services().log().info(std::string("window probe requested") + mainTag() + " phase=" + std::string(toString(services().phase())));
		if (windowProbe_ == nullptr) {
			hostdump::WindowProbeHooks hooks;
			hooks.log = [this](const std::string& line) { services().log().info(line + mainTag()); };
			hooks.writeParameter = [this]() {
				Value current;
				double next = 0.75;
				if (services().parameters().getCurrent(kProbeDouble, current).ok()) {
					next = current.toDouble(0.5) + 0.25;
				}
				std::ostringstream out;
				out << "phase=" << toString(services().phase());
				{
					auto scope = edit("Window probe write");
					const Error e = services().parameters().setCurrent(kProbeDouble, Value(next));
					out << " set probeDouble=" << next << " result=" << (e ? e.describe() : std::string("ok"));
				}
				Value after;
				if (services().parameters().getCurrent(kProbeDouble, after).ok()) {
					out << " readBack=" << after.toString();
				}
				return out.str();
			};
			windowProbe_ = hostdump::windowProbeCreate(std::move(hooks));
		}
		hostdump::windowProbeOpen(windowProbe_);
	}

	/*! A GPU render: on Metal, logs the device and copies the source frame to the output with a
	    blit (or clears it), so the probe exercises the host's GPU path without a kernel. */
	Error renderGpu(RenderContext& context)
	{
#if defined(OFXGRIP_HAS_METAL)
		if (context.outputGpu.api == GpuApi::Metal) {
			std::shared_ptr<metal::MetalContext> backend = metal::MetalContext::forQueue(context.outputGpu.queue);
			if (!backend) {
				return Error::make(ErrorCode::MissingHostFeature, "The host passed no Metal command queue");
			}
			if (!gpuLogged_) {
				services().log().info("metal device=" + backend->deviceName() + " queue=" + std::to_string(reinterpret_cast<std::uintptr_t>(context.outputGpu.queue)) + " needsIntermediateCopy="
				                      + std::to_string(context.outputGpu.needsIntermediateCopy));
				gpuLogged_ = true;
			}
			const GpuImage& out = context.outputGpu;
			const std::size_t outBytes = static_cast<std::size_t>(out.rowBytes) * static_cast<std::size_t>(out.desc.bounds.height());
			metal::MetalCommandBuffer command = backend->commandBuffer();
			if (!command.valid()) {
				return Error::make(ErrorCode::Render, "No Metal command buffer is available");
			}
			const InputImage* source = context.source();
			const bool sameLayout = source != nullptr && source->connected && source->gpu.handle != nullptr && source->gpu.desc.bounds == out.desc.bounds && source->gpu.rowBytes == out.rowBytes
			                        && source->gpu.desc.depth == out.desc.depth && source->gpu.desc.components == out.desc.components;
			Error e = sameLayout ? command.copy(source->gpu.handle, 0, out.handle, 0, outBytes) : command.fill(out.handle, 0, outBytes, 0);
			if (e) {
				return e;
			}
			return command.commit();
		}
#endif
		return Error::make(ErrorCode::Unsupported, "This GPU API is not supported").with("api", std::string(toString(context.outputGpu.api)));
	}

	void dumpInstance(const char* why)
	{
		std::ostringstream out;
		const PropertySet props = ofxServices().instanceProperties();
		out << "instance dump (" << why << ") page=" << ofxServices().resolvePage() << " pageProperty=" << props.getString(resolve::kPropPage, std::string("<missing>"), 0) << " type=" << props.getString(kOfxPropType, std::string("<missing>"), 0)
		    << " pluginHandle=" << (props.has(kOfxImageEffectPropPluginHandle) ? "present" : "missing") << " context=" << props.getString(kOfxImageEffectPropContext, std::string("<missing>"), 0)
		    << " frameRate=" << props.getDouble(kOfxImageEffectPropFrameRate, -1.0, 0) << " effectDuration=" << props.getDouble(kOfxImageEffectInstancePropEffectDuration, -1.0, 0) << " sequentialRender=" << (props.has(kOfxImageEffectInstancePropSequentialRender) ? "present" : "missing")
		    << " srcFilePath=" << props.getString(resolve::kPropSourceFilePath, std::string("<missing>"), 0)
		    << " colourManagementStyle=" << (ofxServices().profile().capabilities.colourManagement ? props.getString("OfxImageEffectPropColourManagementStyle", std::string("<missing>"), 0) : std::string("<host offers none>"));
		const std::vector<double> size = props.getDoubles(kOfxImageEffectPropProjectSize);
		if (size.size() == 2) {
			out << " projectSize=" << size[0] << "x" << size[1];
		}
		out << " par=" << props.getDouble(kOfxImageEffectPropProjectPixelAspectRatio, -1.0, 0) << stateSummary() << mainTag();
		services().log().info(out.str());

		for (const auto& [id, binding] : ofxServices().bindings()) {
			std::ostringstream line;
			line << "  param " << binding.spec.key << " (" << id << ") type=" << binding.properties.getString(kOfxParamPropType, std::string("?"), 0)
			     << " animates=" << binding.properties.getInt(kOfxParamPropAnimates, -1, 0) << " secret=" << binding.properties.getInt(kOfxParamPropSecret, -1, 0)
			     << " enabled=" << binding.properties.getInt(kOfxParamPropEnabled, -1, 0) << " persistent=" << binding.properties.getInt(kOfxParamPropPersistant, -1, 0);
			const int dims = binding.spec.dimensions();
			if (dims > 0) {
				// An integer parameter's range is an int property. A host with typed properties (Natron) refuses a double read of it.
				const bool integer = binding.properties.getString(kOfxParamPropType, std::string(), 0).rfind(kOfxParamTypeInteger, 0) == 0;
				const auto bound = [&](const char* name, int d) {
					if (integer) {
						return static_cast<double>(binding.properties.getInt(name, -9999, d));
					}
					return binding.properties.getDouble(name, -9999.0, d);
				};
				line << " min=";
				for (int d = 0; d < dims; ++d) {
					line << (d ? "," : "") << bound(kOfxParamPropMin, d);
				}
				line << " max=";
				for (int d = 0; d < dims; ++d) {
					line << (d ? "," : "") << bound(kOfxParamPropMax, d);
				}
				line << " displayMin=";
				for (int d = 0; d < dims; ++d) {
					line << (d ? "," : "") << bound(kOfxParamPropDisplayMin, d);
				}
				line << " displayMax=";
				for (int d = 0; d < dims; ++d) {
					line << (d ? "," : "") << bound(kOfxParamPropDisplayMax, d);
				}
				line << " defaultCoordinateSystem=" << (binding.properties.has(kOfxParamPropDefaultCoordinateSystem) ? "present" : "missing");
			}
			Value value;
			if (services().parameters().getCurrent(id, value).ok()) {
				line << " value=" << value.toString();
			}
			services().log().info(line.str());
		}
		for (const ClipSpec& clip : manifest().effectiveClips()) {
			const PropertySet clipProps = ofxServices().clipProperties(clip.name);
			std::ostringstream line;
			line << "  clip " << clip.name << " connected=" << clipProps.getInt(kOfxImageClipPropConnected, -1, 0) << " components=" << clipProps.getString(kOfxImageEffectPropComponents, std::string("?"), 0)
			     << " depth=" << clipProps.getString(kOfxImageEffectPropPixelDepth, std::string("?"), 0) << " par=" << clipProps.getDouble(kOfxImagePropPixelAspectRatio, -1.0, 0)
			     << " frameRate=" << clipProps.getDouble(kOfxImageEffectPropFrameRate, -1.0, 0) << " thumbnail=" << clipProps.getInt(resolve::kClipPropThumbnail, -1, 0);
			services().log().info(line.str());
		}
	}

	hostdump::WindowProbe* windowProbe_{nullptr};
	Subscription destroyLog_;
	Subscription syncLog_;
	std::mutex renderLogMutex_;
	bool renderLogged_{false};
	std::string lastSignature_;
	bool gpuLogged_{false};
};

class HostDumpFactory final : public EffectFactory {
public:
	HostDumpFactory() : manifest_(makeManifest()) {}
	const EffectManifest& manifest() const override { return manifest_; }
	std::unique_ptr<Effect> create() override { return std::make_unique<HostDumpEffect>(); }
	void onLoad(const HostProfile& profile, LogService& log) override
	{
		std::ostringstream out;
		out << "HostDump load: extension properties rejected by the host:";
		for (const auto& [name, accepted] : profile.extensionPropertyAccepted) {
			if (!accepted) {
				out << " " << name;
			}
		}
		log.info(out.str());
	}

private:
	EffectManifest manifest_;
};

void registerPlugins()
{
	PluginRegistry::instance().registerFactory(std::make_unique<HostDumpFactory>());
}

}  // namespace

OFXGRIP_BUNDLE(registerPlugins)
