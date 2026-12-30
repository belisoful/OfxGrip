// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  MiniHost.hpp
	@brief The headless OpenFX host: loads real plug-ins, runs the real action order, tiles,
	       varies render scale and bit depth, renders concurrently, and imitates a named host's
	       quirk profile.

	Introduced in OfxGrip 0.1.0. The mini host implements D-004. A `HostOptions` chooses what the
	host description says, which suites it vends, and which deviations it imitates
	(clips that always report connected, a stub thread suite, a broken message suite V2, images
	whose render scale always reads 1). `MiniHost` drives a plug-in through load and describe;
	`Instance` drives one instance through changes and renders.
*/
#pragma once

#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/minihost/ParamImpl.hpp>
#include <ofxgrip/minihost/PropertySetImpl.hpp>

#include "ofxCore.h"
#include "ofxImageEffect.h"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN
namespace minihost {

class CudaDevice;

/*! What the host claims and how it misbehaves. */
struct HostOptions {
	std::string name{"com.belisoful.ofxgrip.minihost"};
	std::string label{"OfxGrip Mini Host"};
	std::vector<int> version{0, 1, 0};
	std::string versionLabel{"0.1.0"};
	int apiMajor{1};
	int apiMinor{4};
	bool supportsTiles{true};
	bool supportsMultiResolution{true};
	bool supportsMultipleClipDepths{false};
	bool supportsMultipleClipPARs{false};
	bool supportsOverlays{true};
	bool supportsCustomInteract{false};
	bool supportsChoiceAnimation{true};
	bool supportsBooleanAnimation{true};
	bool supportsStringAnimation{false};
	bool supportsCustomAnimation{false};
	bool supportsStrChoice{false};
	bool supportsParametric{false};           /*!< Vends the parametric suite. The curves do not animate. */
	bool destroysEffectBeforeOverlay{false};  /*!< Destroys an effect, draws its overlay, then destroys the overlay. */
	bool dialogSuite{false};                   /*!< Vends the dialog suite. `MiniHost::runDialogs` sends the action. */
	int maxParameters{-1};
	int maxPages{0};
	std::vector<std::string> contexts{"OfxImageEffectContextFilter", "OfxImageEffectContextGeneral", "OfxImageEffectContextGenerator", "OfxImageEffectContextTransition",
	                                  "OfxImageEffectContextRetimer", "OfxImageEffectContextPaint"};
	std::vector<std::string> components{"OfxImageComponentRGBA", "OfxImageComponentAlpha"};
	std::vector<std::string> depths{"OfxBitDepthByte", "OfxBitDepthShort", "OfxBitDepthHalf", "OfxBitDepthFloat"};
	std::string nativeOrigin{"kOfxImageEffectHostPropNativeOriginBottomLeft"};  /*!< Empty withholds the property. */
	bool metalRenderSupported{false};          /*!< The host description's Metal flag. */
	bool openCLRenderSupported{false};         /*!< The host description's OpenCL flag. */
	bool cudaRenderSupported{false};           /*!< The host description's CUDA render and stream flags. */
	std::shared_ptr<CudaDevice> cudaDevice;    /*!< The device of CUDA frames. Null takes the machine's. */
	/*! Whether the inputs of a CUDA render without a stream are still on their way when it starts
	    (Q-RESOLVE-058). */
	bool cudaLateInputs{false};
	std::set<std::string> withheldSuites;      /*!< Suite names (with `:version` for V2) the host does not vend. */
	std::set<std::string> withheldHostProps;   /*!< Host description properties the host lacks. */
	bool clipsAlwaysConnected{false};          /*!< Q-RESOLVE-002 */
	bool emptyClipsStateRegion{false};         /*!< Q-RESOLVE-054: a clip without an input states the project's frame as its region. */
	/*! Renders on every requested thread, whatever thread safety the plug-in declares. */
	bool ignoresThreadSafety{false};
	bool threadSuiteDummy{false};              /*!< Q-RESOLVE-003: `multiThread` runs the function once. */
	bool messageV2Broken{false};               /*!< Q-RESOLVE-007: V2 is vended with null persistent-message pointers. */
	bool imageScaleAlwaysOne{false};           /*!< Q-RESOLVE-010 */
	bool drawSuite{true};                      /*!< Vends the OFX 1.5 draw suite; the overlay interact is then V2. */
	/*! Whether an instance starts with a default given as a fraction of the project in pixels, as
	    OpenFX has it. Resolve does not convert it (Q-RESOLVE-005). */
	bool convertsNormalisedDefaults{true};
	bool cameraSuite{false};                   /*!< Vends Nuke's camera suite. `Instance::setCamera` connects a camera. */
	int planeSuite{0};                         /*!< The highest version of Nuke's plane suite the host vends. Also states that it renders planes. */
	bool canTransform{false};                  /*!< States that the host takes a matrix. `Instance::transform` asks for it. */
	std::vector<std::string> views{"main"};    /*!< The project's views, for version 2 of the plane suite. */
	bool natronExtensions{false};              /*!< States Natron's extensions, with `Point2D` as its native overlay. */
	bool nonConformantInstanceType{false};     /*!< Q-RESOLVE-014 */
	bool paramCopyNoOp{false};                 /*!< Q-RESOLVE-006 */
	bool renderDespiteIdentity{false};         /*!< Q-RESOLVE-027 */
	bool noPluginHandleOnInstance{false};      /*!< Q-RESOLVE-014 */
	bool changeInsideParamSet{false};          /*!< Q-RESOLVE-039: `paramSetValue` delivers `instanceChanged` before it returns. */
	bool framesNeededSkipsUnconnected{false};  /*!< Q-RESOLVE-037: frames-needed has no range property for an unconnected clip. */
	bool colorPageDropsCreationWrites{false};  /*!< Q-RESOLVE-042: a string set during creation on the Color page is lost. */
	bool abortsOnEarlySyncRequest{false};      /*!< Q-RESOLVE-045: every action fails once a sync was requested before the first render. */
	bool generatorOutputWithoutComponents{false}; /*!< Q-RESOLVE-046: a CPU output image states no components when the generator has no input clip. */
	bool dropsOutsideWrites{false};            /*!< Q-RESOLVE-047: a value set outside an action stays out of the saved project. */
	bool timeLineRefuses{false};               /*!< Q-RESOLVE-067: `getTime` and `gotoTime` return `kOfxStatErrUnsupported`, as on the Edit page. */
	bool firstKeyAddsKeyNow{false};            /*!< Q-RESOLVE-048: the first key brings another at the current time with the old value. Two writes before it and the first deletion are lost. */
	bool syncInsideSyncRequest{false};         /*!< Q-RESOLVE-059: the first sync requested during a `syncPrivateData` is delivered on the same thread before the request returns. */
	bool noNeedsSyncing{false};                /*!< The parameter set lacks `OfxPropParamSetNeedsSyncing`, so every save syncs. */
	/*! The OpenFX 1.5 colour management style the host description offers, for example
	    `OfxImageEffectColourManagementFull`. Empty offers none (Q-RESOLVE-028). */
	std::string colourManagementStyle;
	/*! The colourspace name a new instance's clips state, for a plug-in that declared a
	    style. `Instance::setColourspace` changes it. */
	std::string colourspace{"lin_rec709_srgb"};

	/*! A spec-conformant host. */
	static HostOptions spec();
	/*! What the registry records for DaVinci Resolve (free), to be refined by the live probes. */
	static HostOptions resolve21();
	/*! What the registry records for Nuke. */
	static HostOptions nuke();
	/*! What the registry records for Natron. */
	static HostOptions natron();
};

/*! The project an instance lives in. */
struct Project {
	int width{64};
	int height{64};
	double pixelAspect{1.0};
	double frameRate{24.0};
	Time firstFrame{0};
	Time lastFrame{0};
};

/*! One render. An empty window means the whole project at the render scale. A tile size of 0
    renders the window as one tile, and so does an effect that states it takes no tiles. */
struct RenderRequest {
	Time time{0};
	Point2D renderScale{1, 1};
	/*! The part to render, in pixels. Empty renders the project's frame. The output states the effect's whole
	    region of definition beside it, or the project's frame on a host without multiple resolutions. */
	RectI window;
	Field field{Field::None};
	BitDepth depth{BitDepth::Float};
	Components components{Components::RGBA};
	Premultiplication premultiplication{Premultiplication::Premultiplied};
	int tileSize{0};
	/*! The render actions to run at once. A plug-in that is not fully safe, or that declines the host's
	    threading of a frame, gets one. */
	unsigned threads{1};
	bool draft{false};
	bool interactive{false};
	/*! The GPU API to hand frames in. `Metal` uploads the inputs to `MTLBuffer`s, passes the
	    host's own command queue, and reads the output buffer back; `OpenCL` does the same with
	    `cl_mem` buffers and a `cl_command_queue`, and `Cuda` with device memory and, for a plug-in
	    that takes one, a stream. `Cuda` hands out 32-bit float RGBA only, the format the kernel
	    backend writes. Each falls back to CPU frames when the host options or the plug-in
	    descriptor lack the API, or no device exists. */
	GpuApi gpu{GpuApi::None};
	/*! The planes to render, for a host with the plane suite. Empty states none. The color goes to
	    `RenderResult::image`, and every other plane to `RenderResult::planes`. */
	std::vector<std::string> planes{};
	int view{0};
};

/*! What a render produced. */
struct RenderResult {
	ImageBuffer image;
	std::map<std::string, ImageBuffer> planes;
	bool wasIdentity{false};
	std::string identityClip;
	Time identityTime{0};
	int tileCount{0};
	std::vector<OfxStatus> tileStatuses;
	OfxStatus status{kOfxStatOK};
	GpuApi gpu{GpuApi::None};  /*!< The API the frames were handed in. */
	bool ok() const noexcept
	{
		if (status != kOfxStatOK) {
			return false;
		}
		for (OfxStatus s : tileStatuses) {
			if (s != kOfxStatOK) {
				return false;
			}
		}
		return true;
	}
};

class MiniHost;
class EffectObject;
class Clip;
class InteractObject;

/*! One call an overlay made through the draw suite, recorded per instance. */
struct DrawCall {
	std::string op;                /*!< `colour`, `width`, `stipple`, `lines`, `strip`, `loop`, `rect`, `polygon`, `ellipse`, `text`. */
	std::vector<Point2D> points;
	float colour[4]{1, 1, 1, 1};
	float width{0};
	int stipple{0};
	std::string text;
	int align{0};
};

/*! Counts the calls that run at once. */
class CallCounter {
public:
	void enter() noexcept
	{
		const int now = ++running_;
		for (int peak = peak_; now > peak && !peak_.compare_exchange_weak(peak, now);) {
		}
	}
	void leave() noexcept { --running_; }
	int peak() const noexcept { return peak_; }

private:
	std::atomic<int> running_{0};
	std::atomic<int> peak_{0};
};

/*! One effect instance. */
class Instance {
public:
	~Instance();
	Instance(const Instance&) = delete;
	Instance& operator=(const Instance&) = delete;

	OfxStatus instanceChanged(const std::string& paramName, Time time = 0, const char* reason = kOfxChangeUserEdited);
	OfxStatus clipChanged(const std::string& clipName, Time time = 0);
	OfxStatus syncPrivateData();
	/*! Does what OpenFX has a host do before it saves or copies an instance: sends
	    `syncPrivateData` when `OfxPropParamSetNeedsSyncing` is 1 or absent, then sets the
	    property to 0. Returns whether it sent the action. */
	bool prepareToSave();
	/*! Writes the values a saved project holds into another instance's parameters, for the
	    `restore` function of `MiniHost::createInstance`. Call `prepareToSave` first, as a host
	    does. The two differ from the live values only with `HostOptions::dropsOutsideWrites`. */
	void copySavedTo(ParamSet& params) const;
	OfxStatus purgeCaches();
	OfxStatus beginInstanceEdit();
	OfxStatus endInstanceEdit();
	/*! Tell the plug-in that an OpenGL context is attached or detached. The host makes none. */
	OfxStatus openGLContextAttached();
	OfxStatus openGLContextDetached();
	/*! Sends one render action that states an OpenGL render, with no texture behind it. */
	OfxStatus renderInOpenGL(const RenderRequest& request);

	Param* param(const std::string& name) const;
	std::vector<std::string> paramNames() const;
	/*! Writes a numeric value through the host's own parameter store, bypassing the plug-in. */
	void setParam(const std::string& name, const std::vector<double>& value, Time time = 0, bool keyframe = false);
	void setStringParam(const std::string& name, const std::string& value);

	/*! Connects an input clip to an image. */
	void setInput(const std::string& clip, std::shared_ptr<const ImageBuffer> image);
	/*! Gives an input clip a different image at one frame. `clipGetImage` at that time returns
	    it, and the `setInput` image at every other time. */
	void setInputAt(const std::string& clip, Time time, std::shared_ptr<const ImageBuffer> image);
	/*! Has a function make an input clip's image each time the plug-in asks for one, as a host does that
	    renders the effects before this one on demand. It runs inside the plug-in's call. A null image
	    is a frame without one. It does not serve a GPU render. */
	using ImageSource = std::function<std::shared_ptr<const ImageBuffer>(Time time)>;
	void setInputSource(const std::string& clip, ImageSource source);
	/*! The most render actions that were inside the plug-in at once, for this instance. */
	int peakRenders() const noexcept { return renders_.peak(); }
	void disconnect(const std::string& clip);
	/*! Gives a connected clip a plane, or its color in another view than the first. */
	void setPlane(const std::string& clip, const std::string& plane, std::shared_ptr<const ImageBuffer> image, int view = 0);
	/*! Connects a camera input to a camera with these parameters. An empty map disconnects it. */
	void setCamera(const std::string& name, std::map<std::string, std::vector<double>> parameters);
	/*! States a colourspace name on every clip that is not a mask. It has an effect only when
	    the host offers a colour management style and the plug-in declared one. */
	void setColourspace(const std::string& name);
	/*! A clip instance's properties, or null for an unknown clip. A test edits them to stand
	    in for what a host states. */
	PropSet* clipProps(const std::string& clip);
	bool isConnected(const std::string& clip) const;

	OfxStatus clipPreferences();
	/*! Whether the last answer to `clipPreferences` said that the image changes with the time. */
	bool frameVarying() const { return frameVarying_; }
	/*! The region of definition the plug-in answers, or the default (the union of connected
	    inputs, else the project) when it replies default. */
	OfxStatus regionOfDefinition(Time time, Point2D renderScale, RectD& out);
	/*! Asks regions-of-interest for a canonical region of the output. Each input clip starts at that region,
	    as the specification has the host do. Introduced in OfxGrip 0.5.0. */
	OfxStatus regionsOfInterest(Time time, Point2D renderScale, const RectD& region, std::map<std::string, RectD>& regions);
	/*! Asks frames-needed. Each input clip starts at the render time, as the specification has
	    the host do, and `frames` receives the ranges after the plug-in answers. */
	OfxStatus framesNeeded(Time time, std::map<std::string, std::vector<FrameRange>>& frames);
	/*! The range properties the last frames-needed call refused to write. */
	const std::vector<std::string>& framesNeededRejectedWrites() const noexcept { return lastFramesNeededRejects_; }
	/*! Sends an action by name, as a host with an extension does. */
	OfxStatus send(const char* action, PropSet& in, PropSet& out) { return dispatch(action, &in, &out); }
	/*! Asks for the effect's matrix and the clip it moves. */
	OfxStatus transform(Time time, Point2D renderScale, std::vector<double>& matrix, std::string& clip, Field field = Field::None);
	/*! Asks for the frames the effect can render. `out` keeps its value on a default reply. */
	OfxStatus timeDomain(FrameRange& out);
	/*! Offers the output colourspaces the host prefers. `out` keeps its value on a default reply. */
	OfxStatus outputColourspace(const std::vector<std::string>& preferred, std::string& out);
	/*! Asks is-identity. Returns true when the plug-in answers identity. */
	bool isIdentity(Time time, Point2D renderScale, const RectI& window, std::string& clip, Time& identityTime);
	/*! Runs clip preferences, RoD, is-identity, and the sequence-render actions around tiled,
	    threaded render actions. */
	RenderResult render(const RenderRequest& request);

	PropSet& props();
	/*! The handle the plug-in sees for this instance. */
	OfxImageEffectHandle effectHandle() const noexcept;
	EffectObject& object() noexcept { return *object_; }
	MiniHost& host() noexcept { return host_; }
	const std::string& context() const noexcept { return context_; }
	const Project& project() const noexcept { return project_; }
	void setCurrentTime(Time t) noexcept { currentTime_ = t; }
	Time currentTime() const noexcept { return currentTime_; }

	/*! The overlay interact, when the plug-in declared one (phase 3). The draw calls go to a
	    recorder; the pen and key actions take canonical coordinates and OpenFX key symbols. */
	bool hasOverlay() const noexcept { return interact_ != nullptr; }
	/*! The interact version the plug-in declared: 2 with the draw suite, 1 with OpenGL, 0 for none. */
	int overlayVersion() const noexcept { return overlayVersion_; }
	OfxStatus overlayDraw(Time time = 0, Point2D pixelScale = {1, 1});
	OfxStatus overlayPenDown(Point2D canonical, Time time = 0, double pressure = 1.0);
	OfxStatus overlayPenMotion(Point2D canonical, Time time = 0, double pressure = 1.0);
	OfxStatus overlayPenUp(Point2D canonical, Time time = 0, double pressure = 0.0);
	OfxStatus overlayKeyDown(int keySymbol, const std::string& keyString = {}, Time time = 0);
	OfxStatus overlayKeyUp(int keySymbol, const std::string& keyString = {}, Time time = 0);
	OfxStatus overlayGainFocus(Time time = 0);
	OfxStatus overlayLoseFocus(Time time = 0);
	/*! The parameter-edit nesting the plug-in opened through `paramEditBegin`, and the names
	    it gave, for tests. */
	int editDepth() const;
	std::vector<std::string> editNames() const;
	/*! The draw calls of the last `overlayDraw`. */
	const std::vector<DrawCall>& drawCalls() const noexcept { return drawCalls_; }
	/*! How often the plug-in asked for a redraw through the interact suite. */
	int overlayRedrawRequests() const noexcept { return redrawRequests_; }
	/*! The canonical units per screen pixel the next interact action reports. */
	void setOverlayPixelScale(Point2D scale) noexcept { pixelScale_ = scale; }
	/*! The Natron device pixel ratio property, when non-zero (Q-NATRON-003). */
	void setOverlayScreenPixelRatio(double ratio) noexcept { screenPixelRatio_ = ratio; }

	/*! Messages the plug-in posted through the message suite. */
	std::vector<std::string> messages() const;
	std::string persistentMessage() const;
	std::vector<double> progressUpdates() const;
	std::atomic<bool> abortFlag{false};
	/*! The user pressed Cancel in the progress window. */
	std::atomic<bool> progressCancelled{false};

private:
	friend class MiniHost;
	friend struct HostSuites;
	Instance(MiniHost& host, std::unique_ptr<EffectObject> object, std::string context, Project project);
	OfxStatus dispatch(const char* action, PropSet* inArgs, PropSet* outArgs);
	OfxStatus interactDispatch(const char* action, PropSet* inArgs);
	/*! Sends a render action when the plug-in's thread safety allows one more. */
	OfxStatus renderAction(PropSet& in);
	void fillInteractArgs(PropSet& in, Time time) const;
	void recordSaved(const Param& param);

	MiniHost& host_;
	std::vector<std::string> lastFramesNeededRejects_;
	std::unique_ptr<EffectObject> object_;
	std::unique_ptr<InteractObject> interact_;
	std::atomic<bool> frameVarying_{false};
	std::atomic<bool> rendered_{false};
	std::atomic<bool> aborted_{false};
	std::recursive_mutex renderMutex_;
	CallCounter renders_;
	int overlayVersion_{0};
	std::vector<DrawCall> drawCalls_;
	int redrawRequests_{0};
	Point2D pixelScale_{1, 1};
	double screenPixelRatio_{0};
	std::string context_;
	Project project_;
	Time currentTime_{0};
	mutable std::mutex mutex_;
	std::map<std::string, std::unique_ptr<Param>> saved_;   /*!< What a saved project holds. */
	std::vector<std::string> messages_;
	std::string persistentMessage_;
	std::vector<double> progress_;
};

/*! The host. */
class MiniHost {
public:
	explicit MiniHost(HostOptions options = HostOptions::spec());
	~MiniHost();
	MiniHost(const MiniHost&) = delete;
	MiniHost& operator=(const MiniHost&) = delete;

	const HostOptions& options() const noexcept { return options_; }
	OfxHost* ofxHost() noexcept { return &ofxHost_; }
	PropSet& hostProps() noexcept { return hostProps_; }

	/*! Calls `setHost` and the load action. */
	OfxStatus load(OfxPlugin* plugin, const std::string& bundlePath = {});
	/*! Runs describe, then describe-in-context for every context the plug-in and the host share. */
	OfxStatus describe();
	OfxStatus unload();

	/*! Sends the dialog action for each request the plug-in made, in order, and returns the last
	    status. `kOfxStatReplyDefault` when nothing waits. */
	OfxStatus runDialogs();
	/*! Sends the dialog action with a pointer of the caller's. */
	OfxStatus sendDialog(void* userData);

	OfxPlugin* plugin() const noexcept { return plugin_; }
	/*! The effect descriptor's properties after describe, or null. */
	PropSet* descriptorProps() const;
	/*! The described contexts in order. */
	std::vector<std::string> describedContexts() const;
	/*! The parameters a context described, or null. */
	const ParamSet* contextParams(const std::string& context) const;
	/*! The clips a context described, in order. */
	std::vector<std::string> contextClips(const std::string& context) const;
	/*! The properties a context described for a clip, or null. */
	PropSet* contextClipProps(const std::string& context, const std::string& clip) const;

	/*! What each described context lacks or breaks of the specification's rules: a required
	    clip that is missing or optional, a further clip that is not optional outside the General
	    context, a paint brush that takes more than alpha, or a missing `Transition` or
	    `SourceTime` double. Empty for a conforming plug-in. */
	std::vector<std::string> contextProblems() const;

	/*! Creates an instance: instantiates the context's parameters, runs `restore` over them so a
	    test can imitate a host restoring a saved document, then dispatches the create action. */
	std::unique_ptr<Instance> createInstance(const std::string& context, const Project& project, const std::string& resolvePage = {}, const std::function<void(ParamSet&)>& restore = {});

	/*! Every action dispatched, with the handle kind, in order. */
	std::vector<std::string> actionLog() const;
	/*! The most render actions that were inside the plug-in at once, over all instances. */
	int peakRenders() const noexcept { return renders_.peak(); }
	void logAction(const std::string& line);
	void clearActionLog();

private:
	friend class Instance;
	friend struct HostSuites;
	OfxStatus dispatch(const char* action, const void* handle, PropSet* inArgs, PropSet* outArgs);
	void fillHostProps();

	HostOptions options_;
	OfxHost ofxHost_{};
	PropSet hostProps_;
	OfxPlugin* plugin_{nullptr};
	std::unique_ptr<EffectObject> descriptor_;
	std::unique_ptr<InteractObject> interactDescriptor_;
	OfxPluginEntryPoint* overlayEntry_{nullptr};
	int overlayVersion_{0};
	std::map<std::string, std::unique_ptr<EffectObject>> contextDescriptors_;
	std::vector<std::string> describedContexts_;
	mutable std::mutex logMutex_;
	std::vector<std::string> actionLog_;
	std::vector<void*> dialogs_;
	std::recursive_mutex renderMutex_;
	CallCounter renders_;
	bool loaded_{false};
};

/*! Reads a parameter's current numeric value from an instance, for tests. */
std::vector<double> numericValue(const Instance& instance, const std::string& name, Time time = 0);
/*! Reads a parameter's current string value from an instance, for tests. */
std::string stringValue(const Instance& instance, const std::string& name, Time time = 0);
/*! Makes a test image: a horizontal red ramp, a vertical green ramp, constant blue, opaque. */
std::shared_ptr<ImageBuffer> makeRampImage(int width, int height, BitDepth depth, Components components = Components::RGBA);

}  // namespace minihost
OFXGRIP_NAMESPACE_END
