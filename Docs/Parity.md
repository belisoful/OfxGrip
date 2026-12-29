# OfxGrip Parity With FxGrip on macOS

Date: 2026-11-22, updated 2026-12-06. FxGrip `main` at `518e6d9`.

The goal is parity on macOS: every FxGrip subsystem that is not specific to Final Cut Pro has a
counterpart in OfxGrip on the Mac. This document lists each FxGrip subsystem, its OfxGrip
counterpart, and the work that remains. `Docs/Plan.md` section 2 holds the original port mapping.

The inventory compares public headers and their summaries. On 2026-12-05 every FxGrip source unit
(246 units, 88,556 lines) was checked against this matrix, and the units it did not name were read
for their functions. It does not audit behavior class by class. Line counts are FxGrip source
lines (headers and implementation).

## 1. Scope decisions

The developer set these on 2026-11-22.

| # | Decision |
| --- | --- |
| 1 | The Apple-framework subsystems that are not specific to Final Cut Pro are in scope: Space, StoreKit, the window, and the others listed in section 4. |
| 2 | Mac-only code is Objective-C. Swift is used where a framework publishes no Objective-C interface (RealityKit, StoreKit 2), and each Swift part has an Objective-C access point. |
| 3 | Inspector views live in a native window. OpenFX has no inspector views (Q-RESOLVE-019). |
| 4 | Space needs a plan of its own before work starts: the scene source, its parameters, and the split between platforms (section 6). |
| 5 | `FxGripShaderEffect` is not complete in FxGrip. Its port waits for the FxGrip side to settle. |

The developer added decision 6 on 2026-12-06.

| # | Decision |
| --- | --- |
| 6 | FxGrip ports 1:1 on the Mac. Each Apple-framework subsystem gets a seam in `core/`, a Mac implementation over Apple's frameworks, a Windows implementation over Windows libraries, and a Linux implementation over a system library opened at run time where one exists. The common classes change where a Windows or Linux version needs it. |

The developer added decision 7 on 2026-12-29. It replaces decision 5.

| # | Decision |
| --- | --- |
| 7 | Four parts are left out: the views of web pages and videos on Windows, the fragment shader path, a telemetry sink, and an effect's own controls inside the host's panel (decision 3 stays). |

Decision 2 amends decision 5 of `Docs/Plan.md` ("no Objective-C classes"). The static libraries
(`core`, `ofx`, `gpu`, `inference`) stay free of Objective-C. The Mac code lives in one companion
module (section 5).

## 2. Status words

| Word | Meaning |
| --- | --- |
| Parity | The counterpart exists and is tested through the mini host. |
| Partial | The counterpart exists and lacks the listed parts. |
| Missing | No counterpart exists. The work is host-neutral C++. |
| Companion | No counterpart exists. The work belongs in the platform modules (section 5): a seam in `core/` with Mac, Windows, and Linux implementations. |
| Replaced | OpenFX answers the need another way. No port is planned. |
| Excluded | The subsystem is specific to Final Cut Pro. |
| Left out | The developer decided against a port (decision 7). |

## 3. Matrix

### 3.1 Registration, lifecycle, host seam

| FxGrip subsystem | OfxGrip counterpart | Status | Remaining |
| --- | --- | --- | --- |
| Registrars (`Static`, `Config`, `Class`, `Dynamic`), `FxGripPluginData` | Plug-in table, `mainEntry` trampolines, `EffectManifest` in C++ or JSON | Parity | — |
| `FxGripTileableEffect` and its categories | `Effect`, `EffectFactory` in `adapters/fxgrip/`, over the native `ImageEffect` | Parity | — |
| `FxGripTileableGenerator` | `EffectKind::Generator` in the manifest and the descriptor; the `Checker` sample and its bundle test | Parity | — |
| Host seam (`FxGripEffectHost`, `FxGripPluginHost`) | `HostServices`, the C contract, the Rust crate | Parity | — |
| Extension bus (`FxGripExtension`, `FxGripExtensionSystem`), API-traffic and lifecycle notifications | `EventBus`, `Extension`, `ExtensionSystem`, `EffectFactory::describeBus` | Parity | Every declared event posts. Describe-time events post on the factory's describe bus. Range writes post `ApiSetRangePre` and `ApiSetRange`. FxGrip's group start and end, remove, type query, and menu read events are Replaced: OpenFX defines parameters only at describe, and the manifest answers type and options. |
| Parameter-bound extension (`FxGripParameterExtension`, `FxGripCustomExtension`, `FxGripToggleExtension`, 274 lines) | `ParameterExtension`, `ToggleExtension`, `CustomExtension` | Parity | The declaration carries the `extension:<name>` tag at describe, because OpenFX declares parameters before any extension loads. |
| Versioned API wrappers (`*API_v3` to `*API_v7`) | `ofx/api/SuiteApi.hpp`: one typed class per suite version (`ImageEffectApiV1`, `MessageApiV2`), over `Suites` with pointer validation and capability probes | Parity | The C contract does not expose them. |
| Plugin state coder | `RenderSnapshot` and its codec | Parity | — |
| Out-of-band access (`FxGripOOBParameterAccess`) | `EditScope`, `Effect::edit` | Parity | — |
| Versioning (`checkVersion:`, upgrade hook, `priorUuids`) | `Versioning`, `Effect::onMigrate`, deprecated majors, `priorUuids` | Parity | — |
| Project properties (document ID, media folder, aspect ratio) | `TimeService` project size, offset, pixel aspect; `PathService` folders | Partial | No project document identity. No project media folder. |
| Timing (`FxGripTimingAPI_v4`, the `Timing` category, `FxGripTimecode`) | `TimeService`: current time, time bounds, frame rate, effect duration, and each clip's `ClipTiming` (range, frame rate, unmapped range and rate, field order). `RenderInfo` carries the effect duration and every clip's timing. `Timecode`: exact rates, drop-frame counting, fields, text; `movePlayhead` | Partial | OpenFX states no start timecode, drop-frame flag, or retiming speed. The Resolve scripting bridge (D-007) is the route to the timeline's start timecode and drop-frame setting. Resolve states incomplete clip timing (Q-RESOLVE-040). |
| Temporal access (`scheduleInputs`, other-time image requests) | `temporalAccess` manifest flag on the effect or a clip. `Effect::onFramesNeeded` names each clip's frame ranges. `RenderContext::inputAt` fetches an input at another time and holds it until the render returns | Parity | The C contract and the Rust crate do not expose the hook or the fetch yet. |
| `variesWhenParamsAreStatic` | `EffectDescriptor::frameVarying`, the `frameVarying` manifest flag | Parity | A host may keep one frame of any other effect. Effects over `SpaceImageEffect`, `SpaceEffect`, and a generated clip state it by themselves. In C and Rust it comes from a JSON manifest. |
| Errors (`FxGripErrors.h`) | `Error`, `ErrorCode` | Parity | — |

### 3.2 Parameters

| FxGrip subsystem | OfxGrip counterpart | Status | Remaining |
| --- | --- | --- | --- |
| Configuration vocabulary, type strings | `ParameterSpec`, `ParameterType` with the same numbers and strings | Parity | — |
| Flags (`FxGripParameterFlags`) | `HostFlags`, `AppFlags` | Parity | — |
| Object model, groups, subscripts | `Parameter`, `ParameterModel` | Parity | — |
| `FxGripParameterData` mirror (hidden 9998) | The manifest answers type, flags, parent, options, and selector | Replaced | — |
| Meta and tags (`FxGripMetaManager`, `MetaAPI_v1`, `TagsAPI_v1`) | `MetaManager`, `MetaExtension` | Parity | — |
| Target presets, declarative visibility | `MetaExtension`, `Rules`, `Visibility`, `EffectManifest::applyTargetPresetDefaults` | Parity | A target preset applies on a user change, and the default selection's preset applies to the declarations at the first describe. |
| Info, Bounds, Grouping, Dynamic parameter APIs | `Parameter` accessors, `ParameterService` | Parity | — |
| Flag cache, the flags DontDisplayInDashboard, Invalid, CurveEditorHidden, and DontRemapColors | `parseFlags` accepts `dontdisplay`, `curveeditorhidden`, and `dontremapcolors` and drops them (`ParsedFlags::ignored`) | Replaced | OpenFX has no dashboard, no per-parameter keyframe-editor visibility, and no colour management of parameter values. The flag cache and the Invalid sentinel are FxGrip bookkeeping: `ParameterService::getFlags` reads the host each time. |
| RGB with a linked alpha parameter (`FxGripRGBParameter`) | `rgbParam` with `alphaParameter`, a Float or Percent source checked at validation, or a static `alpha`; the render snapshot holds the RGBA | Parity | — |
| Click selectors (`FxGripParameterUtility`) | `ParameterSpec::selector` names an action from `Effect::setClickAction`. A click posts `ParameterClicked`, calls `onParameterClicked`, then runs the named action in place of the button's default action. Another parameter runs the action `Effect::setChangeAction` has under the name when its value changes | Parity | OpenFX clicks arrive as instance changes, so no synthesized selector exists. |
| `FxParameterType` Array (-1) and Dictionary (-2) | `Value` arrays and maps, `ValueDictionary` | Replaced | FxGrip declares no parameter of either type. The two numbers name container values in the type enum, which `NSNumber parameterType` reads back. |
| Float, Int, Percent, Angle, Toggle, Menu, String, Point, RGB, RGBA, Group, PushButton, Help, Custom | Lowered to the OpenFX parameter types | Parity | — |
| FontMenu | `fontParam`: a string-valued choice where the host has one, otherwise a choice, over the `FontCatalog` families. Beside a plain choice, a hidden string (`fontFamilyParameterName`) keeps the family name, and a new instance selects that family by name in this machine's list. A native effect adds the `FontMenu` block | Parity | A family missing from the list leaves the menu where it is and keeps the stored name. |
| Gradient | `GradientData` (stops, sampling, blending, codec); `gradientParam` lowers to Custom; a kernel binds a 256-texel ramp on the CPU, Vulkan, Metal, OpenCL, and CUDA. `GradientEditor`: the ramp, its stops and midpoints, and color sliders as `ViewContent` | Partial | The CUDA upload is tested on the fake driver only. The editor runs in Resolve on the Mac (section 5). |
| Histogram | `HistogramLevels` (per-channel levels, codec, blending); `histogramParam` lowers to Custom. `HistogramEditor`: the channels, their level markers, and the bars an effect measures as `ViewContent` | Partial | The editor runs in Resolve on the Mac (section 5). No shipped plug-in measures the bars; the Views Probe does. |
| ImageRef | An optional input clip named by the parameter's key (`EffectManifest::effectiveClips`), read with `RenderContext::input(key)` | Partial | On the Fusion page an optional clip connects and returns its image (live, Resolve 21.2.0 on Windows). The Edit and Color pages are not checked. Resolve is reported to return no image for a generator's `Source` clip (Q-RESOLVE-009). |
| PathID, `FxGripPathData`, `FxGripPathGeometry` | `Path`: the vertex list, its edits, cubic segments, and a codec. `pathParam` lowers to Custom, and the `PathPart` overlay edits it (section 3.5) | Parity | — |

### 3.3 Inspector controls

OpenFX has no inspector views. A control lowers to standard parameters today. Decision 3 adds a
native window that hosts the real view on macOS.

| FxGrip control | OfxGrip today | Status | Remaining |
| --- | --- | --- | --- |
| Section, Divider | Group; a disabled label whose line is the divider's width (`DividerLayout`: width, margins, height, read from the `width`, `margintop`, and `marginbottom` meta) | Partial, Companion | OpenFX lays out no margins. The window draws the full layout. |
| Banner, Capsule, Status, Progress | Label string or disabled standard parameter | Parity | — |
| Switch | Boolean | Parity | — |
| Presets, with FxGrip's `browser` property | Choice with Default, user, plug-in, Browse, Reveal, Save. Browse opens the preset browser (`TileBrowser`) in the effect's window | Parity | FxGrip shows the browser in the inspector, and an OpenFX inspector takes no views. Linux has no window, so the row says so there. |
| Analyzer | Push button that starts the analysis pass | Parity | — |
| TrackingOpacity | A disabled Double that does not animate; `runAnalysis` holds it at 0 for the pass and restores it | Parity | — |
| Random | Integer from `randomParam`; `rerollButton` declares the reload button, whose click writes a uniform draw in the range | Parity | — |
| Curve, CurveSet (`FxGripCurveData`, `FxGripCurveLUT`, `FxGripCurveSetData`, editor views) | `Curve`: the curve value, the monotone cubic tables, and the keyed set with its keyframe blend. `curvesParam` lowers to Custom, and a kernel binds it as a texture with one 256-texel row per channel (`curveSetImage`). `CurveEditor` and `CurveSetEditor`: FxGrip's strip and stacked editors as `ViewContent` | Partial, Companion | The kernel binding is tested on the CPU. `CurveSetEditor` runs in Resolve on the Mac and on Windows (section 5). |
| LiveImage | `LiveImageFeed`: the latest frame per slot, published from any render thread and scaled to a snapshot, only while a view is in a window. `LiveImageView`: the captioned strip as `ViewContent`. The parameter type is accepted and omitted | Partial, Companion | `LiveImagePublisher` publishes a render's frames from the CPU, Metal, OpenCL, and CUDA; the CUDA copy matches the CPU's on an RTX 5070 Ti, on the default stream. The view runs in Resolve on the Mac with frames from the CPU (section 5). |
| WebView, VideoView, `FxGripURLWhitelist` | `UrlWhitelist`. `MediaView`: a web page, a hosted video, or a movie in the system's player, held to a list of sites. A hosted video's request names the plug-in's bundle in `Referer`, which YouTube requires. Site data stays in memory, and WebM plays in the web view. The parameter types are accepted and omitted | Partial, Companion | The view runs in Resolve on the Mac (section 5). The Windows view is left out (decision 7). |
| ObjectTracker parameter, data, and view | `ParameterSpec::trackerParam`: a static Custom parameter holding `ObjectTrackerData`. `TrackerOptionsEditor`: the options and the analysis state as `ViewContent` | Partial, Companion | The view runs in Resolve on the Mac (section 5). `includeLeadingFilters` has no OpenFX form: the pass reads the effect's own clip. |
| `FxGripWindow` extension | `WindowExtension` over the `NativeWindow` seam: one window per instance, fixed or resizable, with a content view that swaps in place. The window closes with the instance, and the extension notices the user's close. A native effect adds the `EffectWindow` feature | Partial, Companion | The Mac panel and the Windows tool window run in Resolve (section 5). |

### 3.4 Custom values

| FxGrip subsystem | OfxGrip counterpart | Status | Remaining |
| --- | --- | --- | --- |
| `FxGripFrameData` | `FrameData` with disk spill | Parity | — |
| `FxGripDictionary`, `FxGripSectionData` | `ValueDictionary`: scalars, arrays, nested maps, typed access on the same well-known keys including the histogram array, a lock, a codec | Parity | The path-ID accessor is left out: an `FxPathID` names a host shape, and OpenFX has none. `Path` carries the shape itself. |
| `FxGripInterpolatingDictionary` | `ValueDictionary::interpolated` with exempt paths and a custom hook; `interpolateCustomText`; `Effect::interpolateCustom` | Parity | Each animating custom parameter declares the adapter's interpolation callback. The default blends dictionaries, paths, and curve sets. A host without custom animation gets a static parameter. |
| `FxGripMutableParameter`, custom view data delegates | `Parameter`'s typed reads and writes on a Custom parameter route into its `ValueDictionary` on the well-known keys | Partial, Companion | The view data delegates follow the window. |

### 3.5 On-screen controls

| FxGrip subsystem | OfxGrip counterpart | Status | Remaining |
| --- | --- | --- | --- |
| `FxGripOnScreenControl`, hit testing, drag routing | `OverlayControl`, `OverlayInteract` | Parity | — |
| Metal drawing (`FxGripOSC.metal`) | OpenFX draw suite, OpenGL 2.1 fallback | Replaced | — |
| Point, line, rect, rect corner, box, box corner, circle, radius handle, angle dial, rotation handle, polyline, HUD parts | The same twelve parts | Parity | — |
| Curve part, rect rotation handle part | `CurvePart`; `AngleDialPart` on two corners, which `rectParts` adds | Parity | — |
| Editable path part (`FxGripOSCPathPart`, 957 lines) | `PathPart` over a path in a custom parameter or one point parameter per vertex | Parity | A segment press drags the vertex it inserts, and a segment drag moves the path only with the body option. |
| Rich point parts, `FxGripPointOSC` (705 lines), `FxGripPointOptions` | `PointOptions` from a point parameter's `meta`, `RichPointHandlePart`, `PointDividerPart`, `PointLabelPart`, `pointParts` | Partial | The background image is not drawn: the OpenFX draw suite has no image primitive. |
| `FxGripObjectTrackerOSC` | `trackerRegionParts`, `addTrackerRegionParts`: the region body, the corner handles, and the optional rotation dial over the tracker's corner parameters | Parity | — |
| `FxGripEventModifiers` | `OverlayModifiers` with the four queries, a double click timed by the control | Parity | Off macOS, Control deletes and the host keeps the right-button menu. |

### 3.6 Rendering, GPU, color

| FxGrip subsystem | OfxGrip counterpart | Status | Remaining |
| --- | --- | --- | --- |
| `FxGripRect`, tile geometry | `RectI`, `RectD`, `KernelTile` | Parity | The tile carries the full image bounds, as in FxGrip `8add051`. A kernel built with the earlier 544-byte tile still runs. |
| `FxGripMTLDeviceCache` | `MetalBackend` pipeline cache and scratch pool | Parity | — |
| Kernel path (`FxGripKernelEffect`, `FxGripKernelPipeline`, `FxGripKernelLayout`) | `KernelEffect`, `KernelEngine`, `KernelLayout`, `KernelCatalog` | Parity | OfxGrip adds the CPU, OpenCL, Vulkan, and CUDA backends. |
| `FxGripShaderMetadata` | `KernelMetadata` | Parity | The `values`, `frames`, `placements`, and `drawAreas` arrays work as in FxGrip `1957ce0`, `23f448d`, and `0269b52`. A specialization constant whose value the effect does not set is zero, where FxGrip refuses the pipeline. The `colorSpace` block also accepts every `ColorGamut` transfer and gamut name. |
| `FxGripShaderGeometry`, the default bounds of `FxGripTileableEffect` | `KernelGeometry`, `kernelRegionOfDefinition`, `kernelRegionsOfInterest` | Parity | Without a placement or a draw area, the host's own defaults apply: the union of the sources, and the render window of each source. A point parameter holds canonical coordinates, where FxGrip's holds fractions of the image. |
| Primaries conversion (`FxGripShaderConverter`) | `KernelColorPass`, `KernelColor`, `GripColorConvert.slang` on the CPU, Metal, OpenCL, and CUDA backends | Parity | The CUDA build needs its PTX from the NVIDIA toolchain. |
| Fragment shader path (`FxGripShaderEffect`, `FxGripShaderPipeline`, 2,151 lines) | None | Left out | Decision 7. |
| `FxGripColorGamut`, the `ColorGamut` category | `ColorGamut`: five gamuts, nine transfer functions, conversion matrices with Bradford adaptation, and the OpenFX colourspace names. `capabilities.colorManagement` fills `RenderInfo::colourspace` from the host or the Color Space menu, and `RenderSnapshot::colorSpace` resolves it | Partial | OpenFX does not state the curve of a color parameter, so `isGammaColorParameters` and `isLinearColorParameters` have no counterpart. |
| `FxGripImageBuffer`, `FxGripImageCompression` (1,350 lines) | `CompressedImage`, `ImageCompression`: the immutable compressed image, layout conversion, serialization, the built-in LZ4 codec, on the Mac the Compression library's LZFSE, zlib, and LZMA and ImageIO's JPEG, HEIC, and AVIF in FxGrip's lossy envelope, on Linux zlib and liblzma opened at run time, the compression envelope, and the `ImageCodecs` seam | Partial | Windows has WIC's JPEG and HEIC, and no AVIF, LZFSE, zlib, or LZMA. Linux has no LZFSE and no lossy codec. The Metal texture bridge and the `NSImage` preview belong to the Mac module. OfxGrip's layouts are OpenFX's (RGBA, RGB, Alpha; 8-bit, 16-bit, half, float), so FxGrip's gray-alpha and 32-bit integer formats have no counterpart. |
| `FxGripWatermark` | `Watermark` on CPU, Metal, OpenCL, and CUDA frames | Parity | — |
| `FxGripTextImage`, `fxg_drawText:`, `fxg_drawAttributedString:` | `TextImage`: text in a family, size, color, and weight into a premultiplied RGBA8 image, over CoreText on the Mac, GDI on Windows, and FreeType with fontconfig on Linux; the watermark keeps its 5×7 glyph font. A kernel shows the image through an `imageref` value | Parity | The Linux renderer shapes no ligatures or joined scripts. |
| `fxg_compositeCIImage:` (`FxTileImage+FxGrip`) | `compositeOver`: a premultiplied overlay source-over onto a CPU frame with opacity, placed by its bounds; `ofx/effect/RenderComposite.hpp` does it on a render's output in CPU, Metal, OpenCL, and CUDA memory, and `drawText` places a text there, at a pixel or in a canonical rectangle that `textArea` centers on a point parameter | Parity | An OpenGL render is refused. |
| `FxMatrix44` helpers, matrix pixel and image conversions, matrix coding | `Float4x4` in `SpaceMath`; `toPixels` and `toCanonical` for the pixel and image rectangles; the scene snapshot codes its matrices | Replaced | OpenFX hands no tile transform matrix. Render scale and pixel aspect are the whole pixel transform. |

### 3.7 Extensions and state

| FxGrip subsystem | OfxGrip counterpart | Status | Remaining |
| --- | --- | --- | --- |
| Presets, `.fxpreset`, `FxGripPresetsAPI_v1` | `Preset` with its category, thumbnail, and preview movie, `PresetManager`, `Plist`; `watchUserPresets` over `FolderWatcher` | Partial | A watched change reaches the menu at the next parameter change, on a host that lets choices change (not Resolve or Nuke). A keyframed capture carries no key interpolation, which OpenFX does not expose. |
| Preset animations (`FxGripTileableEffect+Keyframes`) | `Effect::setKeyframeValues`, `Effect::removeKeyframes` | Parity | The last fraction lands on the effect's last frame, where FxGrip's lands on its end time. OpenFX gives a keyframe no interpolation, so there is no segment style. |
| Analysis pass (`FxGripAnalysis`) | `Analysis`, `runAnalysis`, `Effect::onAnalyzeFrame` | Parity | — |
| `FxGripI18N` | `I18n`, after the system languages of macOS and Windows | Parity | — |
| `FxGripAboutMenu`, `FxGripDebugMenu` | `About`, `Debug` | Parity | — |
| `FxGripInstanceTracker` | `InstanceTracker` | Parity | — |
| `FxGripRegression` | `Regression` | Parity | — |
| `FxGripGoogleAnalytics` (446 lines) | `TelemetryExtension`: the priority-ordered capture rules with deny by default, the idle latch per event and parameter, the `googleanalytics` property; `TelemetrySink`, the transport seam | Partial | No sink ships (decision 7). |
| Licensing, provider protocol, entitlement | `Licensing`, `LicensingSeam`, `LicensingProviders`, `StoreProviders` (`static`, `trial`, `file`, `fxfactory`, `storekit`) | Parity | — |
| `FxGripFxFactoryProvider` (694 lines) | `FxFactoryLicensingProvider` over `FxFactoryRuntime`; the Mac runtime opens `FxFactory.framework` at run time; `ofxgrip_add_plugin` `FXFACTORY` writes the update policy | Parity | Untested inside Resolve with a registered FxFactory product: that needs a product UUID from FxFactory. |
| `FxGripStoreKit` (864 lines, Swift) | `StoreKitLicensingProvider`: reads the records FxGrip's wrapper app writes into its App Group container, checks each transaction's App Store signature (`StoreKitTransaction`), and opens the app by URL | Parity | The wrapper app stays FxGrip's Swift app. StoreKit sells Final Cut Pro products; an OpenFX product sells through FxFactory or the file provider. |

### 3.8 Inference, tracking, Space

| FxGrip subsystem | OfxGrip counterpart | Status | Remaining |
| --- | --- | --- | --- |
| Inference seam (backend, request, result, passthrough) | `Inference.hpp` | Parity | — |
| `FxGripInferenceBridge` | `InferKitBackend` | Parity | — |
| `FxGripMLCache` (document tier) | `InferenceCache` (memory), `InferenceDiskCache` (disk) | Replaced | — |
| `FxGripMLImageEffect` | `InferenceEffect` | Parity | — |
| `FxGripMLImageGenerator` | `InferenceGenerator` | Parity | — |
| `FxGripMLVideoEffect`, `FxGripMLVideoGenerator` | `InferenceVideoEffect`, `InferenceVideoGenerator` | Partial | The lifecycle, the clip path, and the fallbacks exist. No clip decoder: a subclass reads the clip's frame in `renderFromClip`. |
| `FxGripObjectTracker` (Vision), `FxGripObjectTrackerData`, the tracker half of the analysis pass | `ObjectTracker` with the Vision engine in the Mac module, `ObjectTrackerData`, `ObjectTrackerAnalysis` in `runAnalysis` | Partial | Windows and Linux have no engine until a provider registers one (`setTrackerEngineFactory`). The seed frame of a quadrilateral takes the detected angle, where FxGrip stores zero. |
| Space physics: FMM, particle variation, simulation store, `FxGripSpaceMotion` (pure math) | `SpaceMath`, `SpaceMotion` (motion and particle variation), `ParticleInteraction`, `SimulationStore`, `Fmm` | Parity | Deterministic across machines and architectures (`SpacePlan.md` section 5). |
| `FxGripPhysicsBake` | `PhysicsBake`, loaded by the `physicsBake` property | Parity | Saves at sync and at flush. A render that adds steps asks for the sync. FxGrip never writes its bake back. |
| `FxGripSpaceEffect`, SceneKit engine (6,684 lines with the physics) | `Scene` and `SceneCapture`: the camera and light parameters from `addSceneParameters`, captured into the render snapshot with camera samples one frame on each side | Partial | `SceneEngine` with `CpuSceneEngine`, the reference renderer for the layer plane and billboard particles, `KernelSceneEngine` over `kernels/GripScene.slang` on the CPU, Metal, Vulkan, CUDA, and OpenCL backends, and the effect base `SpaceEffect` with `ParticleEmitter`. The SceneKit engine `makeSceneKitEngine` with a content hook and rigid-body physics that replays from the simulation store, and the inter-particle force on SceneKit particle systems through a custom physics field or a per-system modifier. `SpaceEffectFactory::setSceneEngineMaker` puts an effect on the SceneKit engine, on CPU frames. `setSimulationStartsAtInput` and `setSimulationPreroll` start its simulation at the source's first frame. A 3D effect asks the host for all of the source, so a tile shows the scene of the whole frame. FxGrip's full pixel transform and its layer mesh have no counterpart: an OpenFX host hands the source without the layer's 3D transform. No host camera route: Natron 2.5 vends no camera suite, and Nuke is not yet probed. Section 6. |
| `FxGripRealityKit` (3,001 lines, Swift) | `ParticleSystem` and `ParticleField`: its particle simulation, engine-neutral | Companion | The engine, the geometry, and the post pass. Section 6. |

### 3.9 Final Cut Pro integration

| FxGrip subsystem | Lines | Status | Note |
| --- | --- | --- | --- |
| FCPXML document model, `FxGripFinalCutPro`, pasteboard | 6,173 | Excluded | Section 7. |
| `FxGripFCPXMLAPI_v1` capture and apply | `PresetManager::capture` with `PresetCaptureOptions::keyframes`, `PresetManager::apply` | Parity (function) | A `.fxpreset` with a keyframes section in place of an FCPXML document. Section 7. |
| `FxGripWorkflowMailbox`, `FxGripWorkflowRelay` | 1,382 | Parity (function) | `ChannelMailbox` and `ChannelRelayExtension`. A message carries a preset where FxGrip's carries an FCPXML document. Presets apply on the next callback that allows parameter writes, or without a callback on macOS and Windows with `channelPickup` (off by default). Section 7. |
| `FxGripWorkflow` framework, `FxGripFinalCutHost` | 1,558 | Excluded | The Resolve counterpart is the scripting bridge (D-007). |

### 3.10 Units checked on 2026-12-05 with no port planned

| FxGrip unit | Reason |
| --- | --- |
| `FxGripCommonAPI`, `FxGripPrincipalDelegate`, `FxGripPluginGroupData`, `FxGripRegisteredPlugin`, the parameter library fragments | FxPlug plumbing. `Effect`, `HostProfile`, `PluginRegistry`, and `Parameter` hold the same functions. |
| `FxGripCustomCreationAPI_v1` | The manifest declares the eleven controls by `ParameterType`. OfxGrip has no typed builder for them. |
| `FxGripPluginInfo` | `EffectManifest`, `PluginRegistry`, and `HostProfile`. `EffectIdentity` has no copyright field. `hostIsMotion` is Motion-specific. |
| `NSCoder+FxPlug`, `NSArray+FxPlug`, `NSDictionary+FxGripTileableEffect` | `RenderInfo`, `Codec`, `RenderContext::input`, `ManifestJson`. The camera and lights follow Space. Several tiles per parameter have no OpenFX form. |
| `FxGripTileableEffect+CustomUI` | The window (section 5). |
| `FxGripTileableEffect+PluginProperties` | `isEffectPropertiesInInfo` always returns NO. |
| `FxGripPrimeNumbers` | FxGrip references the table nowhere. |

`FxGripTypes.h` reserves 9991 for About and 9997 for Debug. OfxGrip uses 9993 and 9994, and 9997
for the licensing menu. Only 9995 and 9998 mean the same in both.

FxGrip also uses 9980 for licensing and 9990 for the saved clip of a model's video. Both are outside
OfxGrip's reserved range, 9991 to 9999, so OfxGrip accepts them. An effect with one parameter table for
both frameworks avoids them. OfxGrip saves the clip in the instance state (`SavedInferenceClip`).

## 4. Totals

| Group | FxGrip lines (about) |
| --- | --- |
| Parity, Replaced, or Partial | 55,000 |
| Missing, host-neutral C++ | 13,000 |
| Companion (Mac only) | 11,000 |
| Excluded | 8,000 |

FxGrip is 88,556 source lines with its three companion frameworks (counted on 2026-12-05).
OfxGrip is about 95,000 lines of product code (`include`, `src`, `minihost`, counted on 2026-12-28). The three lower rows are summed from the files named in section 3. The
first row is the remainder. The 2026-11-26 ports (color gamut, timecode, curves, path, URL
whitelist, dictionary) moved about 4,000 lines from the second row to the first. The 2026-12-05
check found about 2,400 lines that the first row counted and that section 3 now lists as Missing,
Partial, or no port planned. The 2026-12-23 FxFactory and StoreKit providers moved about 1,600
lines from the third row to the first. The rows are not yet summed again.

## 5. The platform modules

OfxGrip has host-neutral tools, a native OpenFX layer, the FxGrip adapter, and one platform module per OS. A
subsystem that needs an operating-system library has a seam in `core/` (an interface and a
registration point) and an implementation in each platform module. The Mac module ports
FxGrip's code over the same Apple frameworks. The Windows module uses Windows libraries. The
Linux module opens a system library at run time, as the GPU backends do, or reports the
subsystem unavailable. An OS without an implementation runs the seam's null implementation.

| Subsystem | Seam | Mac | Windows | Linux |
| --- | --- | --- | --- | --- |
| Preset folder watching | Folder watcher (`FolderWatcher`, done) | FSEvents | Change notifications (`FindFirstChangeNotificationW`) | inotify |
| Font list (FontMenu) | Font catalog (`FontCatalog`, done) | CoreText | GDI (`EnumFontFamiliesExW`) | fontconfig |
| Pictures and movies of the preset browser | Media reader (`MediaFile`, done) | ImageIO; AVFoundation, opened at the first movie | The Imaging Component; Media Foundation, opened at the first movie | none |
| Text into an image (`FxGripTextImage`) | Text renderer (`TextImage`, done) | CoreText | GDI, grayscale coverage as alpha | FreeType with fontconfig, opened at run time |
| Image codecs (`FxGripImageCompression`) | `ImageCodecs` | ImageIO (JPEG, HEIC, AVIF) and Compression (LZFSE, zlib, LZMA), done | WIC (JPEG and HEIC in FxGrip's envelope), done | zlib and liblzma, opened at run time (done) |
| Inspector window (`FxGripWindow`) | Window (`NativeWindow`, Mac and Windows done) | AppKit | Win32 | none |
| Inspector views | View content (`ViewContent`: an editor in core C++ that draws through `DrawKit`; Mac and Windows views done) | AppKit | Win32, drawn through Direct2D | none |
| Object tracking (Vision) | Tracker (`ObjectTracker`, `TrackerEngine`; Mac done) | Vision | a model through the inference seam | a model through the inference seam |
| Space (SceneKit, RealityKit) | Scene engine | SceneKit, RealityKit | section 6 | section 6 |
| Store licensing (StoreKit) | `LicensingProvider` (`StoreKitLicensingProvider`, Mac done) | StoreKit 2 through FxGrip's wrapper app | Microsoft Store (`Windows.Services.Store`) | none |
| FxFactory licensing | `LicensingProvider` (`FxFactoryLicensingProvider`, done) | FxFactory, opened at run time | none | none |

The Mac module is the `ofxgrip_mac` static library: Objective-C++ under ARC, in `src/mac/`. It
defines no Objective-C class. The Mac seams of the tools call into it, and it reads their headers
without needing one of their symbols. The Mac sources of the stores are in the same folder and belong
to `ofxgrip_stores`. The other static libraries hold no Objective-C. Two class sources compile into
each bundle: `src/mac/ContentView.mm`, the view of every `ViewContent`, and `src/mac/MediaView.mm`,
the view of web pages and videos.

The Windows window and view are in `src/win/`, in the tools library. Windows are made on the thread
that owns the host's main window. Each window class carries the address of its binary in its name.
The last unload action removes the classes, and a binary that still has a window open stays in memory.

Open design points:

- **Class names in a shared process.** Decided 2026-12-06: a prefix per bundle and version.
  Resolve loads every OpenFX bundle into one process, and the Objective-C runtime holds one
  class per name for the whole process. FxPlug gives each plug-in its own process, so FxGrip
  never met this. Done:
  - `ofxgrip_add_plugin` compiles a bundle's Objective-C classes into the bundle. The plug-in's
    `MAC_CLASSES` and the framework's `OFXGRIP_MAC_CLASSES` list the class names, and the
    framework's `OFXGRIP_MAC_CLASS_SOURCES` lists its class sources.
  - The generated `OfxGripClassNames.h` renames each class to `OG_<identifier>_<version>_<name>`
    with `#define`. Every class source includes it first.
  - The bundle records its prefix in its copy of OfxGrip at load (`MacClassNames.hpp`), so the
    Mac module finds a class with `macClassName`.
  - `scripts/validate-bundle.py` fails a bundle with a class outside its prefix. An integration
    test loads two bundles that compile one class and finds it under each prefix.
  - A Swift part takes a module name made the same way when Swift arrives.
  Windows and Linux have no process-wide class table; their implementations are C++ with hidden
  visibility.
- **The window on the host's main thread.** The plug-in opens a native window inside the host
  process. HostDump 1.9.0 probed Resolve 21.1.1 on the Mac on 2026-12-06 (the quirks registry,
  section 3.1, "Window probe"):
  - Create, `instanceChanged`, and destroy arrive on the main thread on the Edit and Fusion
    pages, so the window opens from a button and closes inside the destroy action with no
    dispatch. Render and `isIdentity` arrive on worker threads, and `getFramesNeeded` mostly
    does.
  - A floating `NSPanel` with `hidesOnDeactivate` off stays above Resolve's main window, whether
    Resolve is active or not. A plain `NSWindow` falls behind the main window. The window is a
    floating panel.
  - A write from the panel inside an edit block, outside any action, reaches the host on both
    pages. The Fusion page's inspector shows it at once. The Edit page's Inspector shows it at
    the next action that reaches the instance.
  - `CurveSetEditor` ran in the window on 2026-12-25 (Curves Probe, the Edit and Color pages). Resolve
    leaves such a write out of the saved project, and the adapter writes it again at the sync
    (Q-RESOLVE-047). The Edit page redraws at the next frame change. The Color page redraws its
    thumbnails at once. Its viewer redraws at the next frame change in Resolve 21.2.0 on Windows 10,
    with "Update while dragging" on and off, the render cache off, and the timeline at full playback
    resolution. In Resolve 21.1.1 on macOS the viewer redrew at once in one run, with the option off,
    and at the next frame change in a later run, with the option on. On 2026-12-26 it redrew at the
    next frame change with the option off, so the option is not the cause. The cause is open.
    Neither page has an undo step that takes the write back. The window follows the system's light or dark appearance.
  - On the Fusion page (2026-12-26, Resolve 21.1.1 on macOS) the viewer redraws at once, Undo and Redo
    follow the edit, and the curves survive a save and a reopen.
  - `CurveSetEditor` keeps an undo history of its own for that reason, with the platform's keys and
    menu rows. The keys ran on 2026-12-25 on the Edit and Color pages (Resolve 21.1.1, macOS), and
    the menu rows on the Edit page: Resolve's own history does not move, also with nothing left to
    undo in the window. The keys ran on the same day in Resolve 21.2.0 on Windows 10. On the Edit page
    Resolve's history list does not move. On the Color page the node and its effect stay.
  - The Windows tool window ran in Resolve 21.2.0 on Windows 10 on 2026-12-25, on the Edit and Color
    pages. Resolve's main window owns it, so it stays above that window, and it runs on that window's
    thread. A curve drawn on either page survives a save and a restart.
  - `GradientEditor`, `HistogramEditor`, `TrackerOptionsEditor`, `LiveImageView`, and `MediaView` ran in
    the window on 2026-12-25 (Views Probe, Resolve 21.1.1 on the Mac). The editors were used on the Edit
    page, and the live images on the Edit and Color pages. The live images of a Metal render ran on
    2026-12-26, also during playback. Edits reach the picture at the next move of
    the playhead and survive a save and a restart. An open window takes the sizes of the next
    `present`, from its upper left corner.
  - Deleting an Edit-page effect keeps the instance alive for Undo, so its window stays open.
    The window closes at destroy (closing the project, quitting).
  Natron and the Linux hosts still need the same probe.
- **Swift.** RealityKit and StoreKit 2 parts are Swift behind an Objective-C access point, as
  FxGrip does with `FxGripStoreKitRegistration.m`.

## 6. Space

`SpacePlan.md` holds the plan. In short:

- The physics core (FMM, particle variation, motion, interaction, simulation store) ports to
  core C++ for every platform, deterministic across machines and architectures.
- The scene source on an OpenFX host is a camera and light parameter set, replaced by a host
  camera where a probe finds one.
- A kernel renderer draws the layer plane and particles on every backend. SceneKit and
  RealityKit are the Mac's full scene engines. Full scenes and rigid bodies stay Mac-only
  (decision S1). Windows and Linux draw particles and the layer plane with the kernel renderer.
- The bake persists through `FrameData` and checks its input signature.

## 7. Final Cut Pro integration on an OpenFX host

The FxGrip subsystems do three things.

| Function | FxGrip | OpenFX counterpart |
| --- | --- | --- |
| Capture the effect's state as a document and apply one, with keyframes | `FxGripFCPXMLAPI_v1` | Host-neutral. Done: `PresetCaptureOptions::keyframes` and the keyframes section of `Preset`. |
| A channel between a companion process and the live instances, with a link status | `FxGripWorkflowMailbox`, `FxGripWorkflowRelay` | Host-neutral. Done: `ChannelMailbox` and `ChannelRelayExtension`, files in a `Channel` folder beside the plug-in support folders, keyed by process and instance. |
| Reach the host: library, timeline, playhead | `FxGripFinalCutHost`, `FxGripFinalCutPro`, pasteboard | Host-specific. On Resolve this is the scripting bridge (D-007). |

Recommendation: do not port the FCPXML document model. Final Cut Pro is its only reader, and it
names an effect by its FxPlug UUID. Build the first two functions as small host-neutral pieces and
the third as the Resolve scripting bridge. The channel is the handoff D-007 already calls for.

## 8. Verification on the Mac

- Resolve 21.1.1: the app-start scan is done (2026-10-14). The 0.5.0 bundles ran on the Edit and
  Fusion pages on 2026-11-26: HostDump and Spot render on Metal through Resolve's queue, Spot
  shows its trial watermark, an Inspector edit re-renders, and the overlay draws on the Fusion
  page. The run found Q-RESOLVE-039 (a hang, fixed) and that Resolve states the page on the
  instance. The same day the 0.5.0 Spot converted around its kernel on the Fusion page with
  its Color Space menu set to Rec. 709, on Metal through Resolve's queue. Resolve names an
  Edit-page clip `Raw` in both colour science modes (Q-RESOLVE-028). On 2026-12-05 HostDump
  1.5.0 read the clip timing on both pages (Q-RESOLVE-040), and HostDump 1.6.0 found that a
  Half or Quarter playback resolution shrinks the project on the Edit and Color pages
  (Q-RESOLVE-041). With the adapter's handling the Edit page at Half reads like the
  Fusion page: scale 0.5 over the full project. HostDump 1.7.0 fetched the frame before
  the render time on both pages, as a Metal buffer at the render's bounds, and HostDump 1.7.1
  confirmed Q-RESOLVE-037 on the Edit page. On 2026-12-06 HostDump 1.9.0 probed the window
  (section 5), and the channel nudge applied a queued preset on the Fusion page once its
  script walked Resolve's lists with `ipairs`. The same script states the timeline size, and
  a HostDump instance added at Half read the full project once the script ran. Open: a node-level effect
  on the Color page, the Presets control, the analysis pass, label strings, an overlay drag,
  a licensed render, and preferred colourspaces in clip preferences.
- Tests: OfxGrip has 1610 on the Mac (2026-12-28). FxGrip has about 3,800.
- Documentation: OfxGrip has five documents. FxGrip has 63 DocC articles.

## 9. Order

1. Run the live Resolve probes on the Mac for what exists. Done for the Edit and Fusion pages;
   section 8 lists what is open.
2. Port the host-neutral C++ parts. Done: color gamut math, timecode, curve data, path data,
   dictionary values with interpolation, the URL whitelist, kernel color conversion, clip timing,
   temporal access, the compressed image, the overlay parts, keyframed capture, the instance
   channel, the custom-parameter interpolation action, every declared event, the
   parameter-bound extension, describe-time target presets, and the parameter flags.
3. Give each omitted parameter type an OpenFX form. Done: font menus, paths, gradients, curve sets,
   and histogram levels. Their editors beyond the host's own come with the window (item 5).
4. Add the generator sample and the remaining inference templates. Done: the `Checker` sample,
   the image generator, and the clip effect and generator. A clip decoder is not part of the
   framework.
5. Settle the platform modules' open design points, then build the window and its views on the Mac and on Windows.
6. Write the Space plan. Done: `SpacePlan.md`. Its section 7 orders the Space work. Steps 1 and 4
   are done, step 2 is done with the host camera probe awaiting a Nuke run, step 3 is done with the CPU
   reference engine, the kernel renderer, and the effect base, and step 5 is done: the SceneKit
   engine with its physics and the inter-particle force.
7. The fragment shader path is left out (decision 7).
