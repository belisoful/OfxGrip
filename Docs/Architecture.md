# OfxGrip Architecture

Date: 2026-10-15. Phase 3.

## Layers

```
 Plug-in author (C++, or Rust through the C contract)
   manifest (EffectManifest, C++, JSON, or the C/Rust builders) · Effect subclass or callback
   table · Slang kernels (GripKernel module; slangc outputs checked in) or hand-written MSL and OpenCL
   · an InferenceBackend for a model
 ────────────────────────────────────────────────────────────────────────────────────────────────
 ofxgrip_c (include/ofxgrip/c) · rust/ofxgrip-sys · rust/ofxgrip
   the C contract over the adapter: manifest building, one callback table per effect, the render
   context, the snapshot, the services, the bundle exports; the Rust crates wrap it
 ────────────────────────────────────────────────────────────────────────────────────────────────
 ofxgrip: the FxGrip adapter (include/ofxgrip/adapters/fxgrip, namespace ofxgrip::fxgrip)
   Manifest (+ JSON, target presets, presets table) · Flags · Events (bus) · Extension (system) ·
   HostServices · Parameters · MetaManager · Preset (.fxpreset) · Presets (manager, control) ·
   ChannelRelay · Regression · Telemetry · KernelManifest (a kernel's records and paths as manifest
   parameters and capabilities) · the manifest records and former names of the native features
   Effect     the author base, an ImageEffect that a manifest describes: FxGrip's hooks, parameter
              objects, framework extensions, RenderContext, EditScope, presets, analysis
   Plugin     registerEffectFactory: one version per major (current and deprecated)
   ManifestPlugin (private)  one version: its manifest, the describe events, the declarations the host
              got; ManifestLowering turns the manifest into native declarations
   EventBusComponent (private)  the event bus and the features of an Effect as one component
   OfxHostServices  HostServices over the instance and its ParamSet; one observer posts the Api events
   KernelEffect  a manifest-based effect over the native KernelPrograms and runKernel
   InferenceEffect  the same over InferencePass
   InferenceGenerator  the generator counterpart: generator inputs instead of a source, a
              placeholder while the backend is not ready or a run fails
   InferenceVideoEffect  a model that writes a whole clip: Idle → Generating → Ready or Failed
              on the generation thread, then frames from the clip; InferenceVideoGenerator
   SpaceEffect  the same over SpaceStage
 ────────────────────────────────────────────────────────────────────────────────────────────────
 ofxgrip: the AEGrip adapter (include/ofxgrip/adapters/aegrip, namespace ofxgrip::aegrip)
   Effect     the author base, one object per process · EffectDescriptor · Parameters (typed handles) ·
              PreRender · RenderSnapshot · RenderFrame · FrameKernel · EffectControl · Instance
   EffectAdapter (private)  the ImageEffect that runs an EffectDeclaration for one instance
 ────────────────────────────────────────────────────────────────────────────────────────────────
 ofxgrip: the native layer (include/ofxgrip/ofx)
   archetypes/  a base class per kind of effect: FilterEffect, GeneratorEffect, TransitionEffect,
                RetimerEffect, TransformEffect, MultiPlaneEffect, KernelImageEffect,
                KernelImageGenerator, KernelTransitionEffect, InferenceImageEffect,
                InferenceImageGenerator, InferenceSequenceEffect,
                SpaceImageEffect; and what the last seven share with the adapter: KernelPrograms,
                InferencePass, InferenceClip, SpaceStage
   features/    licensing, scene capture, physics bake, analysis, object tracking, versioning,
                visibility, localization, About, Debug, a menu of actions, the effect's window,
                instance tracking, the channel to a companion, as components
   ext/         Resolve: the page, source path, source frame, eye, planar images, no spatial
                awareness; ChannelNudge, the script that wakes a plug-in's instances. Nuke: planes,
                views, the matrix in place of an image, cameras. Natron: choices that change, custom
                planes, its channel and mask controls, its overlay handles
   effect/      ImageEffect (one hook per action), registerEffect, the effect, context, clip, and
                parameter descriptors, their lowering, ParamSet, ClipInstance, RenderFrame,
                RenderSnapshot (+ codec), HostInstance, PluginRegistry (one slot per major,
                trampolines, OFXGRIP_BUNDLE), RenderWatermark, RenderComposite, RenderLiveImage,
                forEachPixel (FramePixels), InstanceValue, requestDialog
     NativeSlot (private)  the dispatcher: one catch boundary, host profile at load
     InstanceActions (private)  the actions of an instance over its components and hooks
   components/  Component, a part of an effect with its own parameters and hooks; the blocks an
                author adds: MaskMix, Unpremultiply, ChannelSelect, ColorSpaceMenu,
                FontMenu, GeneratorExtent, TransformParameters, Shutter
   interact/    OverlayInteract over the draw suite or OpenGL; GlFunctions, the OpenGL calls of the
                fallback as a table, opened at run time on Linux; PointerButtons
   host/        HostProfile + Quirks (registry table), the host probe
   api/         Suites, PropertySet, Actions, typed wrappers over each suite version, typed property
                keys, reserved names, the property names of
                Resolve, Nuke, and Natron
 ────────────────────────────────────────────────────────────────────────────────────────────────
 ofxgrip_kernels · ofxgrip_gpu_metal (macOS) · ofxgrip_gpu_opencl · ofxgrip_gpu_vulkan
 · ofxgrip_gpu_cuda (include/ofxgrip/gpu)
   KernelEngine  the backends by API; a dispatch carries the layout, the plan, the packed
                 uniforms and constants, the window, and the images
   CpuKernelBackend  the Slang C++ prelude: ITexture views over CPU frames, bands on the
                 threading service
   MetalBackend  a context per host command queue: pipeline cache, scratch pool, command
                 buffers over MTLBuffer frames and buffer-backed textures (metal-cpp)
   MetalKernelBackend  the engine's Metal path: function constants, textures, samplers
   OpenCLBackend  a context per cl_command_queue: program cache, buffers, blocking fills;
                 the OpenCL library is opened at run time
   OpenCLKernelBackend  the engine's OpenCL path: hand-written OpenCL C under a header made
                 from the kernel's layout
   VulkanBackend  OfxGrip's own compute device behind a loader opened at run time: SPIR-V
                 pipelines, float RGBA uploads, one job per dispatch
   VulkanKernelBackend  the engine's accelerator for CPU frames
   CudaDriver    the CUDA driver API as a table of functions resolved at run time
   CudaKernelBackend  the engine's CUDA path: PTX modules, texture and surface objects over
                 the host's device memory, launches on the host's stream
   MetalWatermark · OpenCLWatermark · CudaWatermark  the marks behind RenderWatermark
   CudaHostWork  the wait for a host's own work on the frames it hands over without a stream
 ──────────────────────────────────────────────────────────────────�
 ofxgrip_inference (include/ofxgrip/inference)
   InferKitBackend  an InferenceBackend over InferKit's C interface, opened at run time
 ────────────────────────────────────────────────────────────────────────────────────────────────
 ofxgrip_stores (the store providers, include/ofxgrip/core)
   FxFactoryLicensing · StoreKitLicensing · StoreKitTransaction · StoreProviders (registration)
 ────────────────────────────────────────────────────────────────────────────────────────────────
 ofxgrip_tools (no host and no effect model, include/ofxgrip/core; no OpenFX include)
   Rules (the visibility expressions) · Types · Error · Value · Codec · Plist · Uuid · SharedFile · FrameData · Services (threads, log,
   paths) · ParameterType · Image (CPU, GpuImage) · ImageCompression (codec IDs, LZ4 block codec,
   envelope, the ImageCodecs seam) · CompressedImage
   KernelLayout · KernelMetadata · KernelGeometry · KernelTile · KernelValues · KernelCatalog (the D-009 contract)
   Overlay (parts, composites, the parameters seam, draw kits), OverlayPath, OverlayPoint
   LicensingSeam (statuses, entitlement, provider, registry) · LicensingProviders (static, trial,
   file) · Watermark · Digest (SHA-256, HMAC) · InstanceChannel · the Space math and simulation
   Inference (request, result, backend, passthrough, frame cache, runner) · InferenceDiskCache
 ────────────────────────────────────────────────────────────────────────────────────────────────
 Hosts: DaVinci Resolve (live, macOS), the mini host (CI on macOS and Linux; CPU, Metal,
        OpenCL, and CUDA frames; the interact and draw suites), Nuke and Natron (profiles only so far)
```

`ofxgrip_tools`, with the GPU and inference libraries, is the GripTruck candidate: it is what
AEGrip will share once the extraction in the host libraries plan happens. `ofxgrip` holds the native
layer and the two adapters, and contains no effect logic. The sources of both that need no OpenFX
header are in `ofxgrip_core`.

A header that moved leaves a forwarding header at its old path for one minor release. The forwarding
header of an adapter header also makes the names of `ofxgrip::fxgrip` visible in `ofxgrip`.

The GPU backends, the kernel engine, the inference backend, and the stores link the tools and nothing
above them. Two checks hold that:

- `cmake/OfxGripCheckLayers.cmake` runs in every build and covers every layer. It fails on an include
  that points to a higher layer, on an OpenFX header in the tools or the stores, on a store provider
  included from above the stores, on a private native header or another adapter included from an
  adapter, and on a forwarding header included from the library. `cmake/OfxGripLayers.cmake` holds the
  order of the layers and lists the tools and the stores.
- `ofxgrip_tools_link_test` and `ofxgrip_stores_link_test` link every object of a layer with only the
  layers under it, so a symbol reached through a forward declaration fails the link.

## Lifecycle

| OpenFX action | What the adapter does | Events |
| --- | --- | --- |
| `setHost`, Load | Fetch and validate suites, build the `HostProfile`, log it, `EffectFactory::onLoad` | Load (describe bus) |
| Describe | Once per slot let observers edit the parameter list and apply the default selections' target presets, validate the manifest, localize a copy of it, fill the native `EffectDescriptor` | AddParameters, Describe (describe bus) |
| DescribeInContext | Declare the context's clips (`EffectManifest::clipsFor`) and the parameters on the native `ContextDescriptor`, which supplies the hidden state parameter and the `Transition` or `SourceTime` double the context requires; a vetoed parameter is left out | DescribeInContext, ApiParameterAddPre, ApiParameterAdd (describe bus) |
| CreateInstance | Create the `Effect`, give it the declarations the host got, bind parameters and clips, load persistence, build the parameter model, load the framework extensions (meta, visibility), load the author's extensions, `onCreate`, flush | CreateInstance (versioning checks and migrates at −19, meta loads at −18, rules apply at −17), FinishSetup, AddedToDocument, Flush |
| InstanceChanged | Map the name to an ID (unknown names ignored), `onInstanceChanged`, button clicks, flush | BeginInstanceChanged, InstanceChanged (target presets at −10, rules at 0), ParameterClicked, Flush (meta saves at −14), EndInstanceChanged |
| SyncPrivateData | Re-apply the rules, commit the persistence blobs into the hidden state parameter | SyncPrivateData |
| RoD, RoI, IsIdentity, ClipPreferences | Build a snapshot at the action time, call the hook, post the event with the hook's answer, answer or reply default | RegionOfDefinition, RegionsOfInterest, IsIdentity, ClipPreferences |
| GetFramesNeeded | Build a snapshot at the action time, call `onFramesNeeded`, answer a retimer's source with the frames on both sides of `SourceTime` when the hook does not, post the event with its answer, write each clip's ranges, skip a range the host does not state (Q-RESOLVE-037) | FramesNeeded |
| Begin/EndSequenceRender | Hooks | BeginSequenceRender, EndSequenceRender |
| Render | Build the snapshot (timed reads + `onBuildSnapshot` + `BuildSnapshot`), fetch output and inputs (RAII; `MTLBuffer` handles when the host enabled Metal), validate depth, install the other-time fetcher, `render(RenderContext&)` | BuildSnapshot, Render |
| DestroyInstance | Unload extensions, delete the effect | DestroyInstance (reverse order) |
| Unload | `EffectFactory::onUnload`, release GPU state after the binary's last plug-in | Unload (describe bus, reverse order) |
| Anything else | `kOfxStatReplyDefault` | — |

OpenFX describes a plug-in on a descriptor, before any instance exists. The describe-time events
post on the factory's describe bus (`EffectFactory::describeBus`), once per registry slot. Every
other event posts on the instance's bus. An observer of a geometry event sees the effect hook's
answer and may change it.

## Rules the code enforces

- Render reads only the `RenderSnapshot`, the images handed to it, and read-only services.
- Render scale and field come from the action arguments, never from an image (Q-OFX-ANY-016).
- The effect sees canonical coordinates at the project's full size. On Resolve's Edit and Color
  pages, a reduced playback resolution shrinks the stated project and keeps the render scale at 1
  (Q-RESOLVE-041). Each instance stores the largest project size of the same shape it has seen in
  its state. When the stated size is smaller, the adapter multiplies the project values, a region
  of interest, and a pen position by the ratio, and divides a render scale and the regions it
  answers by it. An instance that has seen only the reduced size treats it as the full size,
  unless the channel nudge script has stated the timeline size. The script writes the size into
  the channel's `Timeline` folder as a file name keyed by Resolve's process ID, and a same-shape
  stated size at or above the reported size is the full size. The Debug menu's "Reset the full
  project size" row forgets the stored size. The size enters the state at instance creation, and a
  larger size first seen in a render or region action waits there for the host's sync.
- Resolve can lose the state an instance writes on a Color node that is not selected
  (Q-RESOLVE-042). On the Color page the adapter asks for a sync at the first action after each write
  of the state, and each sync writes the state again. It stops after 8 repeats of one state, so a host
  that saves after every write comes to rest. It also asks when the host's copy went back to an older
  state of the instance, or to none. A state the instance never held came from the host and stays.
- Resolve can abort when an instance asks for a sync before its first render (Q-RESOLVE-045). On
  Resolve every request waits for that render. State stored after creation by an instance that never
  renders is written only by an action that allows writes.
- Resolve keeps a value the plug-in sets outside an action, such as from its window, in the running
  instance and leaves it out of the saved project (Q-RESOLVE-047). On Resolve the framework remembers
  each such write, asks for a sync, and sets the value again inside `SyncPrivateData`. A later change
  the host reports, or a later write inside an action, takes its place. The instance state is written
  again the same way. On the Edit page the picture follows such a write at the next frame change or
  action, and undo has no step for it. A write outside an edit scope is refused there, and the log
  says so once.
- Resolve's Fusion page adds a second keyframe beside the first one of a parameter, at the current
  time with the old value, and it can lose the first one while it reports success (Q-RESOLVE-048).
  On Resolve `ParamSet` repeats the first write until the host counts a key, and deletes each key
  the open edit did not write. A key from before the edit stays.
- Every snapshot carries the effect duration and the timing of each clip (`RenderInfo::clips`):
  the inclusive frame range, the frame rate, the unmapped range and rate, and the field order.
  A clip frame rate of 0 means the host states none (Q-RESOLVE-040). On Resolve a connected clip
  whose range is then 0..0 takes the range of the effect's time bounds, so an analysis on the Fusion
  page covers the clip.
- An input at another time comes from `RenderContext::inputAt`, only for a clip the manifest
  marks temporal (or for every clip when the capability is set). The context holds each image
  until the render returns. The effect declares temporal access to the host when any clip is
  temporal, because a host calls frames-needed only then.
- An instance has the clips of the context the host created it for
  (`OfxHostServices::inputClips`). A context's required clips are always present, and every other
  clip is optional outside the General context.
- The host controls `Transition` and `SourceTime`. The effect reads them from
  `RenderInfo::transition` and `RenderInfo::sourceTime`. An effect that declares the parameter
  itself reads it by ID and cannot write it. A retimer's `Source` input holds the frame at or
  before `sourceTime`, and `inputAt` fetches the next one.
- Every parameter read and write goes through `ParamSet`. The adapter's observer of it posts the `Api…`
  events, whether the author, an extension, or a native feature reads or writes.
- Parameter writes outside `CreateInstance`, `InstanceChanged`, `SyncPrivateData`, an interact, or
  an `EditScope` fail with `WrongPhase`.
- Both the hard range and the display range are written for every numeric parameter
  (Q-RESOLVE-004), and `animates` is written for every parameter (Q-RESOLVE-015).
- Message suite V2 is used only when all three pointers are non-null (Q-RESOLVE-007).
- Resolve does not show a message whose text equals the last one it showed. The message service adds
  a space to a repeated text there, except inside a render (Q-RESOLVE-055). The Fusion page shows no
  message at all, so the text also goes to the log (Q-RESOLVE-056).
- Resolve replaces the text of an error message with its own ("could not be run successfully"). The
  message service sends such a text as a plain message there, except inside a render
  (Q-RESOLVE-066). A failed status alone opens no window, so an action still returns its error.
- Resolve gives a generator an 8-bit output. An effect that is only a generator states its deepest
  depth in the clip preferences there, and declares several clip depths, without which Resolve
  ignores the statement (Q-RESOLVE-065). A depth the effect states itself wins.
- Resolve's timeline suite does not tell the time on the Edit page. `TimeService::currentTime` then
  gives the time of the last change the host reported (Q-RESOLVE-067).
- The thread suite is replaced by the plug-in's own pool when the profile says the host's is a
  stub or missing (Q-RESOLVE-003, Q-OFX-ANY-013).
- A connected clip that returns no image is treated as unconnected (Q-RESOLVE-002).
- Host behavior is asked for through `HostProfile::has(Quirk)`, never a host name.
- A Metal render encodes on the host's queue and commits without waiting (`ofxGPURender.h`); on
  the Fusion page the source is copied to a scratch buffer first (Q-RESOLVE-031). The backend's
  process-wide cache holds only immutable pipelines and reusable scratch buffers under a mutex.
- The library has no copy of a GPU frame to memory for a render, because the render would have to wait
  for the queue. An effect that reads pixels on the CPU declares no GPU support.
- An effect declares half floats by default, so a host need not convert them. Resolve's Fusion page
  converts them to 32-bit float for an effect without them (Q-RESOLVE-062). The AEGrip adapter does not
  declare them, because After Effects has none.
- Where the secret flag is permanent after describe (Q-NUKE-010), a visibility rule lowers to the
  enabled flag.

## The native effect

`NativeSlot` (`src/ofx/effect/NativeSlot.cpp`) receives the actions of an `ImageEffect`. It follows
the rules above and knows no manifest and no bus. A manifest-based `Effect` is an `ImageEffect`, so this
slot is the only dispatcher. `registerEffectVersions` registers versions that describe themselves
differently, as the majors of a manifest do.

- Describe and DescribeInContext run on objects made for the call. `EffectRegistration::describer` can
  name another class for them, and the adapter does, so an author's object exists only for an
  instance. CreateInstance makes the object the
  instance keeps, runs `describeInContext` on it, and compares the result with the description.
- Create, change, and sync run the components first, by priority, then the author's hook. The geometry
  actions run the author's hook first, and each component may replace its answer.
- A render runs `ImageEffect::render`, then `Component::rendered`, then the watermarks. A watermark
  that cannot be drawn fails the render.
- A normalized default on a host without the property (Q-RESOLVE-005) is converted to pixels when the
  instance is first created. A value that differs from the declared default stays as it is. When the
  project grows, a converted default that nobody changed moves with it, because an instance created
  at a reduced playback resolution sees a small project first (Q-RESOLVE-041). Every read gives the
  moved value at once. The host's value follows at the next change or sync, so the host's controls
  can show the old number until then. A value the user sets stays, also when it equals the converted
  default.
- No parameter write is legal in a render, a geometry question, or clip preferences, even while
  another thread has an edit open. This holds for a manifest-based effect too.
- An effect whose image changes with the time while its inputs and parameters stay the same sets
  `EffectDescriptor::frameVarying`. A host may keep one frame of any other effect, as Resolve does on
  the Fusion page. The 3D effects and the effects over a generated clip state it by themselves.
- An effect that changes members in `render` declares `InstanceSafe` or `Unsafe`. The framework holds a
  lock (`EffectLock`) for the whole render: one per instance, and for `Unsafe` also one the plug-in's
  instances share. A host that keeps the declared thread safety never waits for it. A `FullySafe`
  render takes no lock.
  - Other hooks take no lock, because a host may ask a geometry question while it holds a lock of
    its own that the render needs. A hook that shares a member with `render` calls `lockMembers`.
  - The plug-in's lock is free while the render waits for an image, so the host can render another
    instance of the plug-in to make that image.
  - The lock does not order frames, and it does not cover the bands of `forEachBand`.
- An exception in a band worker is rethrown on the thread that called `forEachBand`.
- Each OpenFX action, the overlay entry, and the interpolation entry has one catch boundary.
- `HostInstance::restored` tells an opened or copied instance from a new one. The versioning feature
  migrates only a restored instance, because the framework stores state of its own (Q-RESOLVE-041,
  Q-RESOLVE-005) before the feature runs.

- A list that depends on the machine, such as the fonts, can change between the description and an
  instance. `ContextDescriptor::described` gives a declaration what the host was told, and the
  `FontMenu` block repeats it.
- `KernelImageGenerator` adds size controls. An effect that finds its extent another way overrides
  `userPicksExtent`.
- An instance's window is an `InstanceWindow`. The `EffectWindow` feature puts it in a native effect, and
  `WindowExtension` in a manifest-based one.
- `TimeService::movePlayhead` moves the host's playhead. A host that refuses gives `Unsupported`.
- `cameraRays` gives the ray of each pixel of a scene's camera, for a kernel that draws geometry of its
  own. The scene kernel draws the source's plane and particles only.
- A label keeps its letters outside ASCII. Bytes that are not UTF-8 become `?` on a host whose cache
  breaks on them.

## The AEGrip adapter

`adapters/aegrip` gives an OpenFX author AEGrip's way of writing an effect. It holds the concepts of
AEGrip at the commit that `Namespace.hpp` names. An effect of AEGrip compiles after three changes: the paths
of its includes, the namespace, and the macro of its entry. An effect says `using namespace
ofxgrip::aegrip` alone. `CoreNames.hpp` puts the names of the core and GPU tools there too. A name that the
native layer and the adapter both have, such as `RenderFrame`, is the adapter's.

`EffectAdapter` (`src/adapters/aegrip/EffectAdapter.cpp`) is a native `ImageEffect`. AEGrip keeps one `const
Effect` for the process and OpenFX one object per instance, so every `EffectAdapter` shares the
`EffectDeclaration` and holds the instance's data.

| AEGrip | OpenFX |
| --- | --- |
| `preRender` | Runs for the region of definition, the regions of interest, the frames needed, and each render. The same `RenderInfo` must give the same answer |
| `resultFrom`, `setResult` | The region of definition, where the effect states `expandsOutput`. An output pixel outside the result is clear |
| A layer request | The region of interest and the frames of a clip |
| A parameter with the ID 7 | The parameter `p7`, with 7 as its native identifier |
| A layer parameter | An optional clip. `LayerDefault::Self` reads `Source` while the clip has no image |
| A popup | A choice without the separators |
| An angle | A double of the type angle, with the sign turned: an effect counts clockwise, and an OpenFX host counterclockwise |
| A point | A `Double2D`. The effect gets it in the pixels of the render, with y down |
| A 3D point | A `Double3D` in percentages of the layer |
| An arbitrary value | A hidden custom parameter with the base64 of its flat form. Its type interpolates it |
| A `TextValue` parameter | OpenFX's string parameter. The user types in the host's own field, so the adapter makes no control for it. The field takes several lines after `multiline`, for a control of two rows or more, and for a default of several lines |
| A path parameter | Left out. It reads as an empty path |
| `valueInOldProjects` | Written when an instance is restored whose saved state does not list the parameter |
| Sequence data | A blob in the instance state. A copy takes its own identifier at the first change by the user |
| A parameter's control | A panel over the image, which the checkbox after the parameter opens (Q-RESOLVE-019). Hiding an arbitrary parameter hides the checkbox |
| `optionsDialog`, `optionsName` | An Options button with that text. `options` can return a message, which the host shows |
| `setKeys`, `editKeys` | The parameter's keyframes, changed in one undo step. OpenFX states no interpolation, so the host chooses it |
| `setEntries` | The options of the choice. A host that keeps a menu's first entries refuses (Q-RESOLVE-021) |
| `movePlayhead` | `TimeService::movePlayhead` |
| `effectStarts` | The time ranges of the instances that live in this process |
| `pickColor` | The system's color dialog (`core/ColorPicker.hpp`), because OpenFX has none. macOS and Windows have one. Linux answers `Unsupported` |
| `dynamicFlags` | `variesOverTime` reaches the clip preferences. The host asks again after a change of a parameter |
| `EffectFeature` | The same class. `descriptor.add<F>(...)` runs its hooks around the effect's by priority. It can add components of OfxGrip, which exist once per instance (`descriptor.components`) |
| `readInput`, `startProgress` | The clip's image at a time, and the progress suite. A cancel by the user reaches both |
| `EncodedValue` and its parameters | Arbitrary values that hold a gradient, curves, histogram levels, or a tracker's data |

- The effect reads and writes straight color. The `Unpremultiply` block converts the inputs and the output.
- A hook on the main thread edits the instance's data. A render reads the copy that was published after the
  last hook.
- An effect's control hears the presses, drags, releases, and hovers on it, and every key. It writes a
  parameter in a click, a drag, or a key event only.
- A `FrameKernel` made in the effect's constructor or in `setup` is known to the adapter. The effect
  declares a GPU only where every one of its kernels loads. An effect without a kernel that states
  `rendersOnGpu` declares each GPU that runs the pixel and the resampling stage. It draws with
  `RenderFrame::copy`, `drawTransformed`, or `drawDissolve` there.
- `KernelRun` gives a kernel layers for its `imageref` values and its `frames`, pictures that the effect made,
  and places for them. With `KernelAlpha::Premultiplied` the adapter converts every layer before the kernel
  and the output after it, on the frame's own device. Pictures keep their numbers.
- A picture of curves keeps its rows on every device, because the rows of an OpenFX image ascend.
- `pickColor` runs on the thread windows belong to. The effect's lock is free while the dialog is open.

These parts of AEGrip have no counterpart in OpenFX. The functions and the statements exist, so a source
compiles. The log names the statements of an effect that change nothing.

- Nothing calls `command`, `externalDependencies`, `messageReceived`, or `EffectControl::cursor`.
- `PreRender::camera`, `lights`, `background`, and `clip` give nothing, because OpenFX has no composition and
  no function that describes a clip. An effect that asks still makes the statement that AEGrip requires.
- `PreRender::dependsOn` and `Inference::dependsOn` change nothing, because OpenFX has no key of a cached
  frame. A host can show a frame it kept while a model loaded.
- `HostProfile::app` is `HostApp::Unknown`. `HostProfile::native` names the host.
- `DynamicFlags` has three more flags. OpenFX asks for other times and for pixels in actions of their own, so
  these flags are not needed.
- The text form of an arbitrary value stays unused, except the one of a text.
- The adapter leaves out what AEGrip has for Adobe's formats and for its own work: `PixelFormat`,
  `HostPixels`, the row order, the registry of Adobe's quirks, `ControlSession`, and the constants of its
  features' parameters. OpenFX's images are RGBA, so `ImageDesc::channelOrder` has one value.

The features are in `adapters/aegrip/features`. Each has AEGrip's name and shape.

| Feature | Work |
| --- | --- |
| `About`, `Localization`, `Licensing`, `Versioning` | OfxGrip's components do it. A migration runs once when the host opens the project, because OpenFX takes a value then |
| `FontMenu` | AEGrip's popup and its hidden name. The popup of an opened project moves to the name, so a machine with other fonts shows the same family |
| `MenuFeature`, `Debug`, `Visibility`, `InstanceTracker`, `InstanceObjects`, `EffectWindow` | AEGrip's logic over the tools |
| `Analysis` | Runs in the user's click. The records are part of `kInstanceState`, so they follow undo where the host undoes a custom parameter |
| `Channel` | The mailbox of the tools. The hidden integer `ofxgrip_channel` lets a companion wake an instance |
| `PhysicsBake` | OfxGrip's `PhysicsBake`, saved in the instance state. `SimulationBake` is a name for it |
| `Inference`, `GeneratedClips` | OfxGrip's `InferencePass` and `InferenceClip`. The clip is saved in the instance state and does not follow undo |
| `Space` | OfxGrip's `SpaceStage` and `captureScene`, over parameters with AEGrip's identifiers |

- A component exists once per instance and a feature once per effect. The feature finds the component's
  object by the instance's identifier (`src/adapters/aegrip/AppliedComponents.hpp`). The object is shared,
  because a duplicate has its source's identifier until its first change.
- A model and the scene kernel compute on premultiplied color. `renderPremultiplied` gives them premultiplied
  images and converts the result back.
- A component that draws on a GPU without a `FrameKernel` states so in `EffectDescriptor::gpuRenderers`.
- `ContentControl`, `RowContent`, and `ValueControls` put the editors of the tools into a parameter's panel.
  The panel draws an editor's menu itself.
- `CompositionScene` is left out, because OpenFX has no composition. `Space` keeps the identifier of its
  checkbox free.
- `PhysicsBake` and `Licensing` take the folders that AEGrip's constructors take. The bake keeps its files in
  the instance's own cache folder all the same.
- `TextRow` and `makeTextControl` show a text and edit nothing. AEGrip opens a dialog there. OpenFX's string
  parameter makes that dialog unnecessary, so OfxGrip has none.

## State tiers (D-002)

| Tier | Where |
| --- | --- |
| Host parameters | The host's parameter store, the source of truth |
| Persistent framework state | `PersistenceService` blobs, committed into the hidden `ofxgrip_state` string parameter on flush and `SyncPrivateData`. State stored outside instance creation sets `OfxPropParamSetNeedsSyncing`, so the host syncs before it saves or copies the instance. The framework keeps its version record (`ofxgrip.version`) and the meta store (`ofxgrip.meta`) there |
| Shared runtime | Per-instance objects owned by the `Effect` (extensions, caches); none on render paths yet |
| Per render | The `RenderSnapshot` |

## The parameter model (phase 1)

`ParameterModel` builds one `Parameter` per bound host parameter from `ParameterService::ids()`,
in declaration order, with groups as a tree. A parameter reads and writes through the service, so
the API-traffic events fire for every access. `effect[id]`, `effect["key"]`, and `param(...)`
look one up; `parameters().roots()`, `children()`, `descendants()`, and `withTag()` walk the tree.
Tags and meta read from the instance's `MetaManager` when the meta extension is loaded and from the
manifest record otherwise; writes need the manager.

A custom parameter holds text. A host that animates custom parameters asks the plug-in for the
value between two keyframes through the callback the descriptor declares on each animating
custom parameter. The slot finds the instance by its parameter set and calls
`Effect::interpolateCustom`, whose default (`interpolateCustomText`) blends base64 dictionaries,
paths, curve sets, gradients, and histogram levels and holds any other text. A host without
custom animation, or a slot without the callback, declares the parameter static.

FxPlug's parameter types without an OpenFX counterpart lower to standard types:

- FontMenu → a string-valued choice where the host offers one, otherwise a choice. The options
  are the spec's own, or the system's families from `FontCatalog`. The value is the family
  name; on a plain choice the services map it to and from the index the host stores. A family
  the strict label sanitizer would change is left out.
- PathID → a Custom parameter holding base64 `PathData`, which the `PathPart` overlay edits.
- Gradient → a Custom parameter holding base64 `GradientData`. A kernel that binds a gradient
  reads a 256-texel ramp (`gradientImage`). The engine uploads it through
  `KernelBackend::uploadImage` for a GPU frame and leaves it out of the colourspace conversion.
- Curves → a Custom parameter holding base64 `CurveSet`. `ParameterSpec::curves` names the channels.
  A kernel that binds it reads one 256-texel row per channel (`curveSetImage`), uploaded as a
  gradient's ramp is.
- Histogram → a Custom parameter holding base64 `HistogramLevels`.

## The framework extensions (phase 1)

| Extension | Owns | Events and priorities |
| --- | --- | --- |
| `Versioning` (a native component, `ofx/features/`) | The stored schema and plug-in version (`ofxgrip.version`). Runs the manifest's renames and `Effect::onMigrate` when the document is older; records the new version only on success. A deprecated major registers its own plug-in slot. | CreateInstance −19 |
| `MetaExtension` | The `MetaManager`: tags, meta, the tag index; seeds from the manifest additively, merges the stored copy (stored wins), applies target presets in the order values, flags, tags, meta, labels, snaps momentary controls back to their reset value, saves on flush. Off with the manifest property `manageMeta` = false. | CreateInstance −18, InstanceChanged −10, Flush −14 |
| `Visibility` (a native component, `ofx/features/`) | Parsed `visibleWhen` and `enabledWhen` rules and their dependents; sets `Secret` and `Enabled`. Off with `manageVisibility` = false. | CreateInstance −17, InstanceChanged 0, SyncPrivateData 0 |
| `PresetsExtension` | The presets controls: lists the presets for the control's first tag, applies the picked one, records the selection by name (`ofxgrip.selectedPreset` in the meta store), handles Browse, Reveal, and Save. Loaded when the manifest declares a `Presets` control. | CreateInstance −16, InstanceChanged −12, DestroyInstance 10 |
| `Analysis` (a native component, `ofx/features/`) | The `FrameData` store (`ofxgrip.analysis`), its spill directory under the cache folder, and its save on flush. Loaded for an `Analyzer` control or the `analysis` property. | CreateInstance −18, Flush −14 |
| `About`, `Debug` (native components, `ofx/features/`) | The momentary About and Debug menus (parameters 9993 and 9994, appended by `frameworkParameters`). The debug menu needs `debugMenu` and `EffectFactory::allowsDebugFeatures()`. | InstanceChanged −12 |
| `Localization` (a native component, `ofx/features/`) | Runtime localization through the bundle's `.strings` table, by an extension named `I18n` on the bus; the adapter localizes a copy of the manifest at describe. Needs `internationalize` and a table in the bundle. | API label, value, and option events |
| `InstanceTracker` (a native component, `ofx/features/`) | The process-wide instance registry (`trackInstances`). | CreateInstance −20, DestroyInstance 10 |
| `RegressionExtension` | The development-time manifest checks (`regression`). | load |

The author's extensions load after these, so they observe a current parameter model.

A parameter's `selector` names an action. A button runs the one `Effect::setClickAction` has under the
name, and another parameter runs the one `Effect::setChangeAction` has when its value changes.

A `ParameterExtension` is an author's extension that owns one parameter, as FxGrip's
`FxGripParameterExtension` does. Its `declaration()` is the parameter tagged
`extension:<name>`, which the factory appends in `augmentManifest`. At load the extension binds
to the instance's parameter, or declines when the host left it out. `ToggleExtension` and
`CustomExtension` read and write a toggle and a custom text or dictionary.

## Presets (phase 2)

`Preset` is the model and the `.fxpreset` file form: FxFactory's seven keys under their exact
names plus FxGrip's seven sibling keys, parameter-keyed dictionaries with string IDs, values in
FxFactory's encodings (colors and points as dictionaries, toggles as integers). `PresetManager`
captures the instance (state parameters, tags, meta; `PresetNo*` flags opt a section out),
applies inside the tag boundary in the order values, tags, meta with an optional remap, and lists
presets from the manifest's table, the bundle's `Contents/Resources/Presets/<tag>/`, and the user
folder `<support>/Presets/<tag>/`. A `Presets` control lowers to a choice whose options are
computed at describe, so a host that freezes options (Q-RESOLVE-021) still lists what exists.

The presets extension watches each user folder with `FolderWatcher`. A change marks the menus
stale. OpenFX has no idle action, so the next parameter change rebuilds them, on a host that
lets choice options change. A selection maps through the menu the host shows, and a rebuild
moves the index to the recorded preset's new row.

A capture with `PresetCaptureOptions::keyframes` also reads each captured parameter's keys
through `paramGetNumKeys` and `paramGetKeyTime`. The preset stores each key as frames from the
effect's start (`FxGripPresetParameterKeyframes`) and records the frame rate
(`FxGripPresetFrameRate`). An apply deletes the keys of each parameter the preset animates, then
writes the preset's keys from the target effect's start. Key times scale and round to whole
frames when the rates differ. OpenFX exposes no key interpolation, so a preset carries none. The
presets control's Save row captures values only, as FxGrip's does.

A preset may name a category, a thumbnail image, and a preview movie. The two files lie in its media
folder: the preset file's own folder, or the bundle's `Presets/<tag>` folder for a preset from the
manifest. Without a stated file, `Preset::thumbnailFile` and `Preset::previewFile` look for one with
the preset's base name. A path that leaves the folder is ignored, because a preset file is untrusted.

A control with `browser` set to true has a "Browse Presets..." row. The row opens a `TileBrowser` in
the effect's window: the `WindowExtension` the plug-in loaded, or a window of the control's own. The
row is in the menu on every platform, so a saved index means the same row everywhere.

- user presets → the section "My Presets"
- plug-in presets with a category → a section per category
- the other plug-in presets → the section "Built-in Presets"

`TileBrowser` is a tool without a word about presets. It draws through `DrawKit` and reads its files on
a thread of its own through `MediaFile`. The thread calls no host. A pick runs outside any host action,
so the extension applies the preset inside an edit scope, which is one undo step. When the browser
leaves the window, the window shows its earlier content again.

`Effect::setKeyframeValues` writes a preset animation, such as a fade, over the effect's duration. A native
effect gives `ParamSet::setKeys` the keyframes with their times.

## The instance channel

`ChannelMailbox` is the folder a companion process and the live instances share:
`OfxGrip/Channel/` beside the plug-ins' support folders, and under `%LOCALAPPDATA%` on Windows
(`PathService::channelDirectory`, `defaultChannelDirectory`). Windows readers and writers go
through `SharedFile`, so a reader never blocks a replace.
It holds one record per live instance under `Instances/`, the companion's presence in
`Companion.plist`, an inbox per plug-in UUID under `Inbox/`, and the `Outbox/`. A message carries
a property-list value that the mailbox never reads. The relay puts a preset's `.fxpreset` dictionary
there. Every file is an XML property list written to a
temporary name and renamed into place.

`ChannelRelayExtension` loads when the manifest property `channel` is true. It writes the
instance's record at load and refreshes it on a heartbeat thread that touches files only. OpenFX
allows parameter writes only inside certain callbacks, so the relay applies inbox presets on the
host's thread during `InstanceChanged` and `SyncPrivateData`, each inside an `EditScope`. A
message addressed to the instance is removed after it applies. A message for every instance
stays in the inbox, and each instance that is live when it arrives applies it once. A new or reopened
instance leaves the earlier ones alone, because they would overwrite the values it starts with. The
heartbeat removes a message for every instance after `channelBroadcastLifetime` seconds (one day by
default). The link status (unavailable, idle,
connected) goes to the String or Status parameter the `channelStatus` property names.

A host calls an instance only when something changes, so an inbox message waits for the next
callback. The `channel` property also declares a hidden integer, `ofxgrip_channel`. On
Resolve's Fusion page a script changes it through `tool:SetInput`, and the change raises
`InstanceChanged`. `writeResolveChannelNudgeScript` writes that script into Resolve's
`Fusion/Scripts/Utility` folder, where Workspace > Scripts lists it. Resolve's scripting API
reaches no OpenFX parameter on the Edit or Color page, so instances there apply their inbox at
their next callback, or through the pickup.

The manifest property `channelPickup` (default false) applies a waiting preset without a callback:

- The relay's thread looks at the inbox folder about once a second.
- When a preset waits, the thread posts work to the thread the plug-in's windows belong to
  (`postToWindowThread`). The work applies the preset inside an `EditScope`, outside any action.
- While an action runs, or when the host opens no edit block, the preset waits for the next look.
- Work posted before the instance ends finds the relay gone and does nothing.
- Resolve treats the write as an edit in the plug-in's window (Q-RESOLVE-047): the picture follows
  at the next move of the playhead on the Edit and Color pages, and undo has no step for it.
- Linux has no window thread, so presets keep waiting for a callback there.

A native effect adds the `Channel` feature (`ofx/features/Channel.hpp`), which uses the same mailbox. Its
receiver gets the message, so a payload is any property list. It takes the waiting messages at a change
and at a save, and, with a pickup interval, between two actions. The feature declares the hidden integer the
nudge script changes. It shows no status parameter: an effect reads `statusText`.

## Analysis (phase 2)

`runAnalysis` fetches a clip's frames over a range with `clipGetImage` inside the parameter
action that started it, hands each to `Effect::onAnalyzeFrame`, stores the records by frame
index in `FrameData`, reports through the progress suite, and stops on abort. Records larger
than the spill threshold go to files under the cache folder named by a UUID the store carries,
so a reopened document finds them again; a missing file reads as a missing record.
A duplicate of an effect and the saved project name the files the effect has at that moment. A pass
therefore gives its data a new UUID first, writes files of its own, and leaves the earlier ones. A
stored UUID that is no plain file name is dropped, and with it the records in files. The bytes are version
1 unless a frame number needs 64 bits or there are more than 65,535 header entries. Version 2 holds those.

## The C contract and Rust (phase 2)

`ofxgrip_c.h` is additive: a point release adds functions and never changes one. Every object is
opaque, every string UTF-8, every failing call returns a status and leaves a thread-local
message. An effect is a table of callbacks owned by a `CFactory`; the `ofxgrip_effect` behind
the handle is a real `Effect`, so every framework extension applies. The Rust crate wraps the
contract with a `Manifest` builder, an `Effect` trait, and a `bundle!` macro that exports the
three OpenFX symbols; panics never cross the boundary.

## Kernels (phase 3)

A kernel is a Slang compute entry point over the `GripKernel` module (D-009). `slangc` runs when
the author asks (`scripts/ofxgrip-slang.sh`, or `OFXGRIP_SLANGC` at configure time) and its
outputs are checked in beside the `.slang`: the Metal source, the C++ source, the SPIR-V module,
the CUDA source, and one reflection JSON per target. `ofxgrip_add_kernels` embeds them into the
plug-in through `cmake/KernelAdapter.cpp.in`, which compiles the C++ output against the vendored
Slang prelude with the entry symbols renamed per kernel. `KernelLayout` reads the JSON in three
forms: Metal binds by slot (buffers, textures, samplers, function constants), the C++ and CUDA
targets by byte offset into one globals block, and SPIR-V by one descriptor index space in set 0
with constants by specialization ID. `KernelMetadata` reads the `FxGripShader` JSON5 block into
kernel-parameter records, and `KernelManifest` lowers them to manifest parameters. `KernelValues`
resolves a binding plan (which parameter feeds which member, texture, or constant) and packs the
uniforms and the specialization constants for a render. A record of the metadata's `frames` array
binds a texture to the source clip at another time: `offset` frames from the render time,
multiplied by the integer parameter `offsetParameter` names. The effect then declares temporal
access, names those frames to the host, and reads them with `RenderFrame::inputAt`. A frame the host
has no image for reads as transparent black. `KernelCatalog` holds every
implementation of a kernel and resolves one per API, host, and OS: native for the backend, host,
and OS; native for the backend; the universal Slang build; the CPU build. A
kernel effect declares to the host only the GPU paths where every kernel resolves. `KernelEngine` dispatches:
the CPU backend runs the prelude's entry over `ITexture` views in bands; the Metal backend makes
textures over the host's buffers (or blits through an intermediate when the row stride is not
aligned), sets the function constants, and commits without waiting. OpenFX frames are bottom-up,
so the tile carries `kGripTileRowsAscend` and `gripImagePixel` reads rows ascending.

A record of the `values` array is a number the effect computes, such as a color derived from a custom
parameter. The host gets no parameter for it. The effect sets it in `computeValues`,
or in `KernelEffect::onKernelValues` with a manifest, and the render, the regions, and the frames read
the same values. A value the effect does not set is zero. A value of the type `imageref` is an image the
effect draws on the CPU, such as text. The effect sets it in `computeImages`, or in
`KernelEffect::onKernelImages`.

A native effect has the parts of the metadata a manifest-based one has: the rules `visibleWhen` and
`enabledWhen`, buttons, and `gradientsamples`. `ParamSet::handle` names a kernel's parameter. The log
names each word of a parameter record that OfxGrip does not read.

The metadata also states where a kernel's images and drawing go. All of it is in canonical
coordinates, so a proxy render needs no case of its own:

- A record of `placements` shows an image parameter's image with its center at a point parameter, at
  the size of a float or percent parameter. The effect answers the region of definition that holds the
  image, asks the host for the part of the image a render shows, and gives the kernel a tile whose
  `gripTexCoord` for that texture leads to the placed image. A scale of 0 or less hides the image.
- A record of `drawAreas` names two corners, or a center and a radius. The output grows to hold it.
- An effect whose kernels declare neither leaves both answers to the host. An effect without a source
  clip starts from the project's extent.
- A sampler clamps to the edge of its texture. A kernel that shows an image smaller than its output
  tests that the coordinate is between 0 and 1.
- A point with `pixelUnits` reaches the kernel as the pixel it names, in the space of
  `gripImagePixel`. A point's `x` and `y` state its default as fractions of the project.

The module's shape functions return the part of a pixel a shape covers, from 0 through 1:
`gripRect(imagePixel, corner, oppositeCorner)`, `gripCircle(imagePixel, center, radius)`, and
`gripEllipse(imagePixel, center, radii)`. Positions and lengths are in destination pixels. A radius
of 0 or less covers nothing.

The CPU backend's sampler reads a pixel center exactly. A kernel computes a normalized
coordinate in single precision, so the texel position lands a few units in the last place off
the integer. The sampler takes a position within `extent * 2^-21` texels of an integer as that
integer and returns the one texel. A kernel whose gain is 1 over a region therefore returns the
source there bit for bit, which a host's 8-bit write shows (255 stays 255).

## The Vulkan accelerator (phase 4)

No OpenFX host delivers Vulkan frames, so the Vulkan backend serves CPU renders. A dispatch
names it in `KernelDispatch::accelerator`, and the engine runs a dispatch with a CPU destination
on that backend. `VulkanContext` opens the loader at run time (`vulkan-1.dll`, `libvulkan.so.1`,
`libvulkan.1.dylib`), picks the device with a compute queue (a discrete GPU first, a software
device last), and enables the shader features a kernel's SPIR-V may declare. A job uploads each
source as float RGBA, binds the uniforms, the tile, the sources, the sampler, and the
destination from the descriptor layout, dispatches, and reads the float destination back before
it returns. A module whose SPIR-V version or capabilities the device lacks is refused with the
capability named. The texel conversions are the CPU backend's, so one SPIR-V build serves every
depth and layout.

- A native kernel effect opts in by overriding `cpuAccelerator`, and a `KernelEffectFactory` with
  `setCpuAccelerator(GpuApi::Vulkan)`. The default is the CPU backend.
- `OFXGRIP_KERNEL_ACCELERATOR` (`vulkan` or `none`), read at the load action, overrides the
  setting. The load action logs the accelerator and opens its device.
- No device, no SPIR-V build, or a failed accelerated dispatch → the CPU build renders the frame
  and the log says why.
- macOS reaches Metal through MoltenVK. A machine with no GPU runs Mesa's software driver.

## OpenCL kernels

`slangc` emits no OpenCL C. An author who wants OpenCL frames writes `<kernel>.cl` beside the
`.slang`, and `ofxgrip_add_kernels` embeds it. The metadata, the parameters, and the bindings stay the
Slang kernel's. `OpenCLKernelBackend` compiles the source under a header it makes from the C++
target's layout. The header declares the uniforms as `grip.values`, the textures by their names, each
specialization constant as a macro, and the functions of the `GripKernel` module.
`include/ofxgrip/gpu/OpenCLKernelBackend.hpp` lists them.

- Every kernel of an effect has a `.cl` → the effect declares OpenCL to the host.
- A kernel has none → the host hands the effect other frames.
- The backend reads and writes the host's buffers in place, in every depth and for RGB frames too. On
  the Fusion page it copies a source first (Q-RESOLVE-031).
- Sampling follows the CPU backend, so both read the same texels.
- The conversion kernel has a `.cl`, so a color-managed effect keeps its OpenCL frames.

## CUDA (phase 4)

`CudaDriver` declares the part of the CUDA driver API the backend calls and resolves it from
`nvcuda.dll` or `libcuda.so.1` at run time, so the backend builds without a CUDA toolkit and a
plug-in loads without an NVIDIA driver. `CudaKernelBackend` runs in the context the host made
current and on the host's stream. It loads the kernel's PTX once per context, binds the globals
block the CUDA reflection layout describes, and launches one block per threadgroup:

- The uniforms and the tile → device memory, by pointer.
- A source → a texture object with normalized coordinates, bilinear filtering, and clamp-to-edge
  addressing: over the host's pitched memory when the frame meets the device's texture
  alignment, over an array filled by a copy otherwise (and always on the Fusion page,
  Q-RESOLVE-031).
- The destination → a surface object over a float RGBA array, copied into the window of the
  host's frame after the launch.
- A specialization constant → a plain value in the block.

The emitted kernel writes raw float RGBA. A 32-bit float frame gets the result in one copy on the
device. A frame of another depth gets it through host memory, where the depth changes. The
globals live in the module's constant memory, which every launch of the module shares, so the
backend waits for the stream under the module's lock. That wait covers the copy out of the
kernel's array. A converted result needs a second wait, so a dispatch leaves nothing unfinished.

A host that supplies no stream can still have a copy into the source on a stream of its own
(Q-RESOLVE-058). Before such a render the framework waits for the whole context
(`CudaHostWork`), once after it fetches the images and again after an image fetched during the
render. With a stream there is no such wait: the host has ordered its work on it.

The PTX comes from NVIDIA's `nvcc`
(`scripts/ofxgrip-slang.sh --targets cuda --nvcc <path>`, or `OFXGRIP_NVCC` at configure time).
A kernel with no PTX has no CUDA implementation, and its effect does not declare CUDA.

### Color

A kernel's metadata block names the space it computes in: `colorSpace: { transfer, primaries }`.

- `transfer` → `linear` (the default), `gamma`, or a `ColorTransfer` name. `gamma` keeps an
  encoded host's curve and encodes a linear host's frames with sRGB.
- `primaries` → `host` (the default) or a `ColorPrimaries` name.

The frames' colourspace reaches the render in `RenderInfo::colourspace`, an OpenFX native name,
for an effect whose manifest sets `capabilities.colorManagement` or whose descriptor sets
`colourManagement`:

- OfxGrip declares the full colour management style where the host offers OpenFX 1.5 colour
  management, and reads the output clip's `OfxImageClipPropColourspace`.
- The adapter adds the Color Space menu (`ofxgrip_colorspace`, ID 9992). A native effect adds it
  with the `ColorSpaceMenu` block (`colorSpace`). `Automatic` follows the
  host. Any other choice names the colourspace, which serves a host that names none
  (Q-RESOLVE-028).
- `RenderSnapshot::colorSpace` resolves the name to a gamut and a transfer. A name `ColorGamut`
  does not implement resolves to nothing, and the kernel reads the frames as they are.
- Resolve 21.1.1 offers colour management and names an Edit-page clip `Raw`, under DaVinci YRGB
  and under DaVinci YRGB Color Managed. A Fusion-page instance receives no name. On Resolve
  the menu is the working source (Q-RESOLVE-028).

`runKernel` puts the conversion into the kernel's space and back on the dispatch
(`KernelColorPass`). `KernelEngine::run` converts each RGB or RGBA source and frame into a 32-bit float
scratch image, runs the kernel into a scratch destination, and converts the result into the
host's frame. The conversion is the embedded kernel `kernels/GripColorConvert.slang`
(`KernelColor.hpp`): decode, a 3×3 gamut matrix, encode, on unpremultiplied components when a
curve applies. It runs on the frames' own backend, and a backend supplies the scratch images
through `KernelBackend::makeScratch` (memory on the CPU, a pooled buffer on Metal, device memory
on CUDA). CPU frames convert on the CPU backend whatever accelerator runs the kernel. A
colour-managed effect declares a GPU path only where `KernelEngine::convertsColorOn` is true.
An effect that chains kernels clears `dispatch.color` in `onPrepareDispatch` for the passes that
read another pass's result.

## Inference (phase 4)

`Inference.hpp` is the seam between an effect and the engine that runs a model: named inputs and
scalar parameters in, named outputs out, synchronously. The framework links no engine.
`PassthroughInferenceBackend` returns its input, so an effect renders without weights.
`InferenceRunner` runs a backend on a thread of its own while the caller waits and polls for an
abort; an aborted call returns at once and the run still completes. `InferenceCache` keeps each
frame's output under a signature (the backend, the render scale, the frame's parameters, each by its
exact value); a new
signature clears it, and the least recently used frames leave past the byte limit. Each frame also
keeps the `pixelFingerprint` of its source. A host can change a frame's source and send no action,
as Fusion does when a tool before the effect changes, so every render compares the fingerprint. A
different one runs the model again for that frame and leaves the others. The comparison takes about
2 ms for an HD float frame.
`InferenceDiskCache` is the disk tier. It keeps one file per output, named by the SHA-256 of the
signature and of the source image's description and pixels. The same model, parameters, and
input pixels give the same key in any instance, document, or process, so an output survives a
restart of the host, a copied effect reuses it, and it is never served for other pixels. A file
is written under a temporary name and renamed into place. The least recently used files leave
past the folder's byte limit. An effect turns the tier on with `setDiskCacheLimit`; the folder
is `inference` under the plug-in's cache directory. The tier is off by default, because
hashing the source (about 0.2 s for an HD float frame) and writing the output cost more than a
fast model saves.
`InferencePass` runs a frame for every inference effect: cache, source → request → runner → output →
destination, with the output converted to the destination's depth and layout and resampled when
the model returns another size. `InferKitBackend` adapts InferKit's C interface, opened from a
library path at run time: an image crosses as a float pixel buffer with the top row first, and a
pixel-buffer output becomes an image with the bottom row first.

`InferenceGenerator` runs the same pass with no source. Its request carries `generatorInputs`,
and the inputs join the cache signature. The backend can draw by the time alone, so the disk key of a
pass without a source includes the frame. While the backend is not ready, and after a failed
run, it draws `writePlaceholder`. `InferenceVideoEffect` runs its model once per generation,
off the render path, and the per-frame cache is off. The result's `video` output names the
clip as a path or a `file://` URL. A render before the clip is ready draws the source, or the
placeholder in `InferenceVideoGenerator`. A render after it calls `renderFromClip`, which the
subclass implements with its own decoder. The path of the clip is saved with the instance, by
`SavedInferenceClip` and by each render, and a reopened instance starts out ready. The run's thread
calls nothing of the host, so a path enters the saved state at the first action after the run.

## Platforms (phase 4)

- **Resources.** `ofxgrip_add_plugin(... RESOURCES <folder>)` copies a folder into `Contents/Resources`
  before the bundle is signed.
- **Language.** String tables follow the user's system languages on macOS and Windows, then `LC_ALL`,
  `LC_MESSAGES`, and `LANG`. `OFXGRIP_LANGUAGE` comes first.

- **macOS.** One universal binary in `Contents/MacOS`, signed with its resources.
- **Linux.** `Contents/Linux-x86-64` or `Contents/Linux-aarch64`. A version script exports the
  three OpenFX entry points. `OFXGRIP_STATIC_CXX_RUNTIME` (on by default) links libstdc++ and
  libgcc into the plug-in, so the bundle does not depend on the host's C++ runtime. The C
  library of the build machine sets the oldest distribution a bundle loads on.
- **Windows.** `Contents/Win64`, or `Contents/Win-arm64ec` for an ARM64EC build.
  `OFXGRIP_AUTHENTICODE_COMMAND` signs each built `.ofx`.
- Each GPU runtime that a machine may lack is opened at run time: OpenCL, Vulkan, CUDA, and
  InferKit on every platform, and OpenGL on Linux. Its absence makes a backend unavailable and
  never stops the plug-in from loading. A Linux plug-in's load-time dependencies are the C
  library and the math library; `scripts/validate-bundle.py` fails a bundle that lists a GPU
  runtime among them.
- `OpenCLContext` resolves every OpenCL function it calls from `OpenCL.dll`, `libOpenCL.so.1`,
  or the OpenCL framework. A host that renders with OpenCL has the library loaded, and the
  open finds that copy by name. `OFXGRIP_OPENCL_LIBRARY` names another library. A plug-in that
  cannot open the library declares no OpenCL render to a host that offers one, so the host
  hands it CPU frames.
- macOS and Windows ship OpenGL with the system, so the adapter links it there.
- No static destructor calls a GPU driver. A plug-in's static destructors run while the
  operating system unloads the binary, under the loader lock on Windows, and a driver called
  there can wait forever: the NVIDIA Vulkan driver never returns from destroying a device. The
  shared kernel engine, the shared Vulkan device, and the OpenCL contexts live in objects that
  are never destroyed. The adapter counts the binary's loaded plug-ins and, on the last unload
  action, calls `KernelEngine::releaseDeviceState` and `OpenCLContext::releaseAll`. The
  Vulkan backend lets go of its device, the CUDA backend unloads its modules, and the OpenCL
  contexts release their programs, buffers, and queues. A later load opens everything again.
  A host that skips the unload action leaves the state to the process's end.

## Compressed images

`CompressedImage` keeps an image's pixels compressed in memory and decompresses them on demand.
The codec IDs match FxGrip's. OfxGrip builds in LZ4, written from the block format's public
specification, so a payload decodes the same on every platform. Before LZ4 the built-in codec
takes a horizontal delta per channel and groups each component's bytes by significance. On
macOS the Compression library's LZFSE, zlib, and LZMA are built in behind the same filter, and
ImageIO's JPEG, HEIC, and AVIF are built in where the system encodes them. A lossy payload is
FxGrip's: a binary property list with the color container, the alpha container, and their
depth. Any other codec comes from an `ImageCodec` a provider registers with `ImageCodecs`; WIC
is the planned Windows source. An image whose codec is unavailable, fails, or
does not shrink the pixels stores them verbatim. `envelopeCompress` wraps any byte payload with
the codec and length, for state blobs.

## Overlays (phase 3)

`OverlayControl` owns `OverlayPart`s and routes pen and key events to them: hit test last-added
first, drag with the Shift (constrain, snap 45°) and Alt (fine, anchor center) modifiers, draw
through a `DrawKit`. Parts read and write parameters through the `OverlayParameters` seam, so
the core tests them without a host. The adapter's `OverlayInteract` creates the effect's control
over the instance's `ParamSet`, brackets a drag in one `EditScope`, and draws through the draw
suite when the host passes a draw context or through OpenGL otherwise. The OpenGL kit calls
through a `GlFunctions` table and is a no-op without an OpenGL library or a current context. On
Linux the table comes from `libGL.so.1` or `libOpenGL.so.0`, and the context check asks GLX and
EGL. Hosts that draw their own point handles (`Quirk::NativeXYHandles`)
make the point parts stand down. A drag writes a parameter's value. It writes a keyframe at the
overlay's time only when the parameter already has keys. After a parameter change the native layer asks
the host to redraw the overlays of that instance (Q-RESOLVE-057).

The modifier convention is FxGrip's: Alt is a fine drag, Shift constrains, the delete modifier
(Command on macOS, Control elsewhere) clicks a vertex away, and on macOS a Control press goes to
the host for its contextual menu. OpenFX reports no click count, so the control times two
presses on one part and calls the part's `doubleClick`. The adapter opens the drag's edit before
the press, so an insert or a delete on the press undoes with the drag that follows.

`PathPart` (`OverlayPath`) draws and edits a `PathData`: vertex and tangent handles, a body drag,
and, when editable, inserting, deleting, and a double-click corner toggle. It reads a path
parameter through `OverlayParameters::getPath`, which the adapter serves from a custom or string
parameter holding base64 text, or from one point parameter per vertex. `OverlayPoint` reads
FxGrip's point options from a point parameter's `meta` map and builds the pinned, speed-scaled,
constrained handle, the axis divider, and the hover label. `CurvePart` draws a display-only
Catmull-Rom curve through point parameters.

With `PathPartOption::Drawing` the user draws the path itself. While the path is open, a press adds a
corner and a press on the first corner closes the path. The part then takes every press that no other
part takes, so `kPathPartAll` leaves the option out. A native effect declares the parameter with
`addPath`, whose handle reads a `PathData`, and `pathCoverage` gives a pixel's share of the closed
outline with a soft edge. `EllipsePart` and `EllipseRadiusHandlePart` do for two radii what the circle
parts do for one.

## Short forms for a native effect

| Name | What it does |
| --- | --- |
| `forEachPixel`, `readPixel`, `writePixel`, `PixelF` | A CPU frame, one function per pixel, on the host's threads |
| `grownByPixels` | A region of interest with a filter's reach around it, in any resolution and pixel aspect |
| `ClipInstance::image` | One frame of a clip outside a render, for a measurement |
| `addPercent`, `addPath` | A part from 0 to 1, and a path |
| `SchemaRenames::values` | The value a parameter has in projects older than the parameter |
| `InstanceValue<T>` | A value of a type of the effect's own that the project keeps beside the parameters |
| `SceneCaptureOptions`, `MaskMixOptions` | A scene without the camera controls, and the label and default of the mix |

`runRenderStage` resamples straight color correctly. A mean of straight colors counts the color of
transparent pixels, so the function multiplies by the alpha first and divides after. It copies only the
pixels the window needs. An effect that adds pixels up in stages of its own calls
`premultiplyStageImage`.

OpenFX lets an effect draw a control inside the host's parameter panel (`kOfxParamPropInteractV1`).
OfxGrip does not use it: Resolve has no such controls (Q-RESOLVE-019). An effect shows its own controls
in its window (`EffectWindow`).

## Licensing (phase 3)

The manifest's `licensing` block names a provider from the `LicensingProviders` registry. The
`Licensing` feature (`ofx/features/`) caches the provider's status so a render never waits on a store, mirrors it
into a hidden toggle, puts the license state and the entitlement into every snapshot, and offers
the provider's actions through one momentary menu. After `render()` the adapter applies the
watermark the status calls for (`RenderWatermark`): the CPU composite in the core, the Metal
and OpenCL blend kernels over the host's frame, or the CPU composite between two copies of a
CUDA frame, placed on the whole frame so tiles line up. The
built-in providers are `static` (a status set in code), `trial` (days from first run, recorded in
the support folder), and `file` (an HMAC-SHA256-signed license file, which needs a `secret` setting:
without one no file unlocks the product). A trial, an offline grace period, and a license with an end
can lapse while the host runs, so a render asks a provider again once a minute unless it reports a lapse
itself (`reportsLapses`). `licensedVersion` also applies to a status that the provider reports. The store
providers `fxfactory` and `storekit` register beside them under their own names (D-010).
`StoreProviders.cpp` is the one source that includes them, and the feature's source calls it when
the plug-in loads.

## Rules

`Rule` parses the expression language of `Rules.hpp` (keys, literals, `==` `!=` `<` `<=` `>` `>=`,
`in`, `&&` `||` `!`, parentheses). A choice compared with a string literal compares through the
option key. The manifest's `validate()` parses every rule and rejects an unknown key, so a broken
rule fails at describe, never in the inspector.
