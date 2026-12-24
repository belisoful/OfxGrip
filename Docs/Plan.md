# OfxGrip Plan

Date: 2026-10-14. Status: phases 0 and 1 are on `main`; phase 2 is built and verified (218 tests under debug, ASan+UBSan, TSan, and the x86_64 slice, including the Rust sample bundle driven through the mini host). The instance probes ran on the Edit and Fusion pages on 2026-11-26; a node-level effect on the Color page remains.

OfxGrip is the OpenFX counterpart of FxGrip: a C++20 framework for OpenFX image-effect plug-ins
that gives Resolve, Fusion, Nuke, and Natron plug-ins what FxGrip gives Final Cut Pro and Motion
plug-ins. It ships on macOS, Windows, and Linux. DaVinci Resolve 21.1.1 free is the live test host.

This plan applies the accepted EveryGrip decisions (`Research/Decisions.md`, D-001 to D-007), the
design synthesis (`Research/Comparison.md`), the host libraries plan (`FxGrip/Local/Cross-Host
Analysis/06 Host Libraries Plan.md`), and the host quirks registry (`Research/Host Quirks
Registry.md`). Where this plan departs from an earlier decision, the departure is listed in
section 1 and proposed in `Research/Decisions.md`.

## 1. Decisions this plan rests on

| # | Decision | Source |
| --- | --- | --- |
| 1 | OfxGrip 1.x is self-contained C++20 in its own repository, with no shared-library dependency. GripTruck is extracted later from the working host libraries, and OpenGrip 1.0 targets the 2.x host libraries. | Host Libraries Plan, decisions 2, 4, 14 |
| 2 | **OfxGrip is built before AEGrip.** Resolve free is installed; the Adobe hosts need a subscription. This supersedes the Host Libraries Plan's build order (decision 16, AEGrip first). AEGrip is developed as far as the SDK allows while the subscription waits. | D-008, accepted 2026-10-14 |
| 3 | The author API is C++. A C contract (`ofxgrip_c.h`) over the same objects and a Rust crate over the C contract follow, so Rust effects and Rust libraries (InferKit's planned C API) can take part. | Host Libraries Plan, decision 15; D-008, accepted 2026-10-14 |
| 4 | One GPU engine with Slang kernels plus native backends (Metal first on macOS; CUDA, OpenCL, and Vulkan on Windows and Linux; a CPU backend everywhere). The effect declares to the host only the GPU paths where every kernel resolves. | Host Libraries Plan, decisions 11, 13; Slang confirmed 2026-10-14 |
| 5 | Static linking, hidden visibility, a versioned inline namespace, no Objective-C classes, Metal through metal-cpp. Resolve loads plug-ins in process. Amended 2026-11-22: a Mac companion module holds Objective-C and Swift code for the Apple-framework subsystems; the static libraries stay free of Objective-C. Amended 2026-12-06: each such subsystem has a seam in `core/` and Mac, Windows, and Linux platform modules (`Docs/Parity.md` section 5). | Host Libraries Plan, section 5 |
| 6 | Every render reads one immutable render snapshot built at render start from timed parameter reads. Render paths are thread-safe. | D-002, D-003 |
| 7 | A headless mini OFX host runs the real action order, really tiles, varies render scale and bit depth, renders concurrently, and can imitate a named host's quirk profile. CI runs it on every platform with sanitizers and a coverage gate. | D-004 |
| 8 | Host behavior is asked for by quirk key, never by host name. The registry entries compile into a `HostProfile` table; probed capabilities override the table. | D-005 |
| 9 | The reference repositories under `OfxGrip/local/` are concept-only. The official OpenFX 1.5.1 headers (BSD-3) are vendored under `external/openfx/`. Resolve's extension property names are declared in OfxGrip's own header. | D-001 |

## 2. What OfxGrip ports from FxGrip

The FxGrip profile (`Research/Analysis/FxGrip.md` §13) divides FxGrip into what is neutral in design and what is FxPlug-bound. OfxGrip ports the first group and writes OFX-native replacements for the second.

| FxGrip subsystem | OfxGrip counterpart | Phase |
| --- | --- | --- |
| Registration record (`FxGripTypes.h` keys, `FxGripPluginData`) | `EffectManifest`: identity, kind, version, deprecated majors, capabilities, clips, parameters, host inclusion. Authored in C++ or JSON. Lowered to OFX descriptors at describe time. | 0 |
| Parameter configuration vocabulary and `FxParameterType` | `ParameterSpec` with a numeric ID, a string key, a neutral type, host flags, app flags, tags, meta, options with stable keys, and visibility rules. | 0 |
| `FxGripParameterFlags` with app bits packed into the host word | `HostFlags` and `AppFlags` as two separate sets. Nothing is packed into a host property. | 0 |
| Extension bus (`NSPriorityNotificationCenter`, `FxGripExtension`) | `EventBus` with priorities, veto and override, and `Extension` observers keyed by `key()`. Lifecycle events cover the OFX action set; API-traffic events wrap every parameter read and write. | 0 |
| Host seam (`FxGripEffectHost`, `FxGripAPIAccessing`) | `HostServices` interfaces (identity, profile, parameters, edit scope, time, images, persistence, feedback, threading, logging) implemented by the OFX adapter and by the mini host. | 0 |
| Plugin state (`pluginState:` coder) | `RenderSnapshot`: every state parameter's value at the render time, the host render information, and the license state, with a versioned codec. Built at render start from timed reads. | 0 |
| Parameter object model (`FxGripParameterBase`, typed classes, groups, subscripts) | `Parameter` objects over the parameter service; `effect[id]` and `effect["key"]` lookups; groups with children. | 1 |
| `FxGripParameterData` mirror | Not needed on OFX for type, flags, or menus (OFX answers them). Kept only for app flags and the click selector. | 1 |
| Meta and tags (`FxGripMetaManager`, `MetaAPI_v1`, `TagsAPI_v1`) | `MetaManager` persisted in a hidden string parameter through `syncPrivateData`. Same record shape, same reverse index, same locking. | 1 |
| Target presets and declarative visibility | `visibleWhen` and `enabledWhen` rules plus target presets, applied in `instanceChanged` by setting `Secret` and `Enabled`. | 1 |
| Presets (`FxGripPreset`, `.fxpreset`) | `Preset` model and apply path in the fixed section order, `.fxpreset` XML plist read and write on every platform, user folder per OS. | 2 |
| Versioning (`checkVersion:`, upgrade hook) | Stored schema version in the hidden state parameter; a migration table (renames, value transforms); deprecated majors registered beside the current major. | 1 |
| Out-of-band access (`FxGripOOBParameterAccess`) | `EditScope` over `paramEditBegin`/`paramEditEnd`; writes allowed only in the actions OFX permits, checked per phase. | 1 |
| Analysis pass (`FxAnalyzer`, `FxGripFrameData`) | `AnalysisJob` driven from a push button in `instanceChanged`, fetching clip images with the progress suite; `FrameData` with disk spill in the per-OS cache directory. | 2 |
| Custom inspector controls (Section, Banner, Status, …) | Resolve has no inspector views (Q-RESOLVE-019). Each control lowers to standard parameters: Section → group, Banner/Status → label string, Switch → boolean, Presets → choice, Divider → label. The control vocabulary stays so one manifest serves every host. | 2 |
| On-screen controls (`FxGripOSCPart`) | `OverlayControl` and `OverlayPart` in the core (point, line, rect, circle, angle dial, polyline, box, HUD; composites; Shift and Alt modifiers); the adapter's `OverlayInteract` over the OFX draw suite (1.5) with an OpenGL 2.1 fallback that stands down without a current context. | 3 |
| `FxGripMTLDeviceCache`, `FxGripImageBuffer` | `GpuImage` descriptor (API, device, queue, handle, layout) and a per-queue resource pool; CPU `ImageView` with pixel-format dispatch. | 0 (CPU), 1 (Metal) |
| Licensing (`FxGripLicensing`, provider protocol) | `LicensingProvider` interface, entitlement, and `LicensingExtension` in the core with the built-in `static`, `trial`, and `file` providers; license state in the render snapshot; the watermark after render on CPU, Metal, and OpenCL frames. Providers per store are a separate decision (D-010). | 3 |
| Shader metadata (`FxGripShaderMetadata`, JSON5 in shader source) | `KernelMetadata` scans the `FxGripShader` JSON5 block in the `.slang` source, and `KernelManifest` lowers it to `ParameterSpec`s; `KernelLayout` binds the globals from the slangc reflection JSON (D-009). | 3 |
| Inference seam (`FxGripInferenceBackend`) | `Inference.hpp` (request, result, backend, passthrough, frame cache, runner), `InferenceDiskCache` (the disk tier), and `InferenceEffect`; `InferKitBackend` over InferKit's C interface. The engine runs on the runner's thread, never on the render thread. A Wraz server over HTTP is open. | 4 |
| I18N, About and Debug menus, instance tracker, regression | Extensions over the event bus. Menus become choice parameters. | 2 |
| Registrars (`PROPlugInRegistering`) | Bounded plug-in table with one generated `mainEntry` trampoline per plug-in; `OfxGetNumberOfPlugins`/`OfxGetPlugin` from one macro. | 0 |
| Space, RealityKit, StoreKit, the window and its views, Vision tracking | A seam in `core/` with Mac, Windows, and Linux platform modules (decided 2026-12-06). The Mac module is Objective-C, with Swift behind an Objective-C access point where a framework requires it (decided 2026-11-22). `Docs/Parity.md` holds the full matrix and the open design points. | Later |
| FCPXML, workflow extensions | Specific to Final Cut Pro. The host scripting bridge (D-007) covers Resolve's Lua and Python later. `Docs/Parity.md` section 7 lists the host-neutral parts. | — |

## 3. Phases

Each phase ends with the Full Check green (section 6) and a live run in Resolve where it applies.

### Phase 0: walking skeleton (this session)

- Repository, CMake, presets, vendored OpenFX headers, CI workflow.
- Core: `Types`, `Error`, `Value`, `Flags`, `Manifest` (+ JSON), `Events` and `Extension`, `HostServices`, `HostProfile` with the quirk table, `RenderSnapshot` and codec, `Image` (CPU).
- OFX adapter: suites with pointer validation, typed property access, action decoding into a closed enum with typed arguments, descriptor lowering from the manifest (always both ranges, explicit `animates`, no Integer2D/3D on hosts that lack it), effect instance lifecycle, render path with timed reads, single catch boundary per entry point, plug-in table and bundle macro.
- Plug-ins: `HostDump` probe (host description, suites, extension-property acceptance, action log) and `OfxGripGain` (CPU filter built on the framework).
- Mini host: loads a bundle, implements the suites, runs the real action order, tiles, renders concurrently, injects quirk profiles. First tests.
- Bundle packaging on macOS (`X.ofx.bundle/Contents/MacOS/X.ofx`, `Info.plist`), an install script that copies (never links, Q-RESOLVE-025), a validator.
- Live: install both plug-ins in Resolve, record Q-RESOLVE-001 and the capability-dump entries in the registry. Done 2026-10-14 for the app-start scan and 2026-11-26 for instances on the Edit and Fusion pages (registry section 3.1).

### Phase 1: parameter model, state, Metal (built 2026-10-14)

- Done: runtime `Parameter` objects, groups, lookups (`effect[id]`, `effect["key"]`). Meta and tags in `MetaManager`, persisted through the state parameter by `MetaExtension`. `visibleWhen` and `enabledWhen` rules (`Rules.hpp`) applied by `VisibilityExtension`; target presets and momentary reset values applied by `MetaExtension`. Versioning and migrations (`VersioningExtension`, `Effect::onMigrate`, deprecated majors as their own plug-in slots). `Effect::edit` over `EditScope`.
- Done: Metal backend (`include/ofxgrip/gpu/MetalBackend.hpp`) through metal-cpp with the host's command queue, a pipeline cache and scratch pool per queue, `GpuImage` over `MTLBuffer` frames, and the Fusion-page intermediate copy (Q-RESOLVE-031). `Gain` renders Metal frames; `HostDump` passes them through with a blit.
- Done: mini host Metal frames on macOS (`RenderRequest::gpu`); quirk profiles for Resolve, Nuke, Natron.
- Resolve behavior probes (registry section 5, step 2): a Metal render through Resolve's queue ran on the Edit and Fusion pages on 2026-11-26. Open: a node-level effect on the Color page, masks, the thread suite, an overlay drag.

### Phase 2: presets, analysis, controls, extensions (built 2026-10-14)

- Done: `Plist` (an XML property-list codec), `Preset` with FxFactory's seven keys and FxGrip's seven sibling keys, read against FxGrip's reference vector when the sibling checkout is present. `PresetManager` captures and applies inside the tag boundary with a remap hook, lists manifest, bundle, and user presets, and files user presets under the per-OS support folder. The `Presets` control lowers to a choice listing Default, user presets, plug-in presets, Reveal, and Save; the selection is recorded by name in the meta store.
- Done: `FrameData` with size-gated spill to the cache folder, `AnalysisExtension` persisting it in the state parameter, `runAnalysis` fetching clip frames through `clipGetImage` inside a parameter action with progress and abort, `Effect::onAnalyzeFrame`, and the `Analyzer` control that starts the pass.
- Done: control lowering: Section → open group; Banner and Divider → label-mode strings (disabled single-line fields where label strings do not persist, Q-NUKE-009); Status, Capsule, Progress → disabled standard parameters the effect writes into; Switch → boolean; `InDebugMode` parameters start hidden.
- Done: `I18n` (`.strings` tables under `Contents/Resources/<lang>.lproj`, describe-time manifest localization, runtime label and value round trips), `About` and `Debug` menus as momentary choice parameters, `InstanceTracker`, and `Regression` checks. All gated by manifest properties.
- Done: the C contract `include/ofxgrip/c/ofxgrip_c.h` (manifest building, a callback table per effect, render context, snapshot, services, bundle exports) and the Rust workspace under `rust/`: `ofxgrip-sys` (raw bindings, links this build or builds the libraries with the `cmake` crate), `ofxgrip` (safe API, `Effect` trait, `bundle!` macro), and `examples/gain-rs`, packaged as `OfxGripGainRs.ofx.bundle` by `OFXGRIP_BUILD_RUST=ON` and tested through the mini host. The crates live in this repository as a workspace; moving them to their own repository is a later decision.
- Open: Resolve behavior probes for phase 1 and 2 features (presets control, analysis pass through `clipGetImage` in `instanceChanged`, label-mode strings). Instances now run on the Edit and Fusion pages, so these can be driven.

### Phase 3: overlays, GPU engine, licensing (built 2026-10-15)

- Done: the overlay model in the core (`Overlay.hpp`: parts, composites, modifiers, the `OverlayParameters` seam, a recording draw kit) and the adapter's `OverlayInteract` over the draw suite, with the OpenGL fallback and the interact trampolines; the mini host implements the interact and draw suites and records draw calls.
- Done: the D-009 kernel pipeline. `kernels/GripKernel.slang` (with the rows-ascend amendment), `KernelLayout` over the reflection JSON, `KernelMetadata` over the JSON5 block, `KernelTile`, `KernelValues` (uniforms, specialization constants), `KernelCatalog` with the resolution rules (native for backend, host, and OS over native for backend over universal over CPU), `KernelEngine` with the CPU backend over the Slang C++ prelude and the Metal backend over buffer-backed textures, `KernelEffect` and `KernelEffectFactory`, `ofxgrip_add_kernels` embedding checked-in slangc outputs, and the `Spot` sample. The conformance suite compares Metal against the CPU backend per depth and per kernel mode (`tests/gpu/KernelEngineTests.cpp`, `tests/integration/SpotBundleTests.cpp`).
- Done: the OpenCL backend (`OpenCLBackend`), OpenCL frames in the mini host, and the Gain sample's OpenCL kernels.
- Done: licensing (`Licensing.hpp`, `LicensingProviders.hpp`, `Watermark.hpp`, `Digest.hpp`): the provider interface and registry, the built-in `static`, `trial`, and `file` providers, the manifest's `licensing` declaration, the hidden status toggle and the licensing menu, the debug menu's override rows, the license state and entitlement in the snapshot, the C contract's `ofxgrip_snapshot_license_state` and the Rust `Snapshot::license_state`, and the watermark after render on CPU, Metal, and OpenCL frames.
- Deferred to phase 4: the CUDA and Vulkan kernel backends and their golden images. The development Mac now has a Vulkan runtime (Homebrew `vulkan-headers`, `vulkan-loader`, `molten-vk`, `vulkan-tools`, `glslang`, installed 2026-10-15; the loader finds MoltenVK through `/opt/homebrew/etc/vulkan/icd.d` with no environment variable) and the CUDA 13.4.92 headers (`APIs/cuda-13.4.92/include`, from NVIDIA's `cuda_cudart` and `cuda_crt` redistributables; headers only, since no CUDA runtime or `nvcc` exists for Apple silicon). The Vulkan backend can therefore be built and golden-imaged here; the CUDA backend can be compiled against the headers with the driver API loaded at run time, but its golden images still need a machine with an NVIDIA GPU. The catalog already knows the targets and `scripts/ofxgrip-slang.sh` emits `.cu` and `.spv` on request.

### Phase 4: Windows and Linux (in progress, 2026-11-11)

- Done: the Linux build. GCC 13 builds every target with the project's warning set, and the suite passes on `Linux-aarch64` in a local Ubuntu 24.04 virtual machine. The CI job builds, tests, and validates the bundles on `ubuntu-24.04` x86_64 and blocks. A plug-in links libstdc++ and libgcc statically (`OFXGRIP_STATIC_CXX_RUNTIME`) and exports the three OpenFX entry points only.
- Done: the Vulkan kernel backend (`VulkanBackend`, `VulkanKernelBackend`). No host delivers Vulkan frames, so it accelerates CPU renders on a device OfxGrip opens through a loader found at run time. `KernelLayout` reads the SPIR-V reflection as a descriptor layout. The conformance suite compares it with the CPU backend in every depth on MoltenVK (Apple M1 Max) and on Mesa's software driver (Linux). `KernelEffectFactory::setCpuAccelerator` and `OFXGRIP_KERNEL_ACCELERATOR` select it; the CPU build renders when the device or the dispatch fails.
- Done: the CUDA kernel backend (`CudaDriver`, `CudaKernelBackend`, `CudaWatermark`) over the driver API, resolved at run time, with no toolkit needed to build. Its declarations of the driver's structures and functions were checked against NVIDIA's `cuda.h` 13.4.92. The tests drive it through a fake driver. `scripts/ofxgrip-slang.sh` emits the CUDA source and, with `nvcc`, the PTX; the kernels' CUDA sources and layouts are checked in.
- Done: the inference seam (`Inference.hpp`, `InferenceEffect`) and the `InferKitBackend` adapter over InferKit 0.4.0's C interface, tested against a stand-in library.
- Done: `OFXGRIP_AUTHENTICODE_COMMAND` signs each built `.ofx` on Windows. The OpenCL test context falls back to a CPU device, so the OpenCL tests run on pocl.
- Done: the CUDA backend on a real device (2026-11-26, RTX 5070 Ti, driver 595.71, CUDA 13.2). Three tests compare the backend and the watermark with the CPU on the device's primary context and pass with PTX built on that machine. `CudaKernelBackend::accepts` keeps an effect from declaring CUDA on a driver older than the toolkit that built its PTX.
- Done: checked-in PTX for Spot and the fixture kernels, built with the CUDA 12.8 toolkit (`.version 8.7`, `-arch=compute_75`). A driver refuses PTX from a newer toolkit, and 12.8 is the release Resolve 21 names as its floor. A kernel effect declares a GPU path only where its backend runs and loads every kernel's build.
- Open: Spot's CUDA render through a host. No mini host frame is a CUDA frame, and no live CUDA host has run it. No CUDA golden image exists.
- Done: the Windows x64 build. MSVC 19.51 builds every target with `/W4 /WX` and the suite passes on `windows-2025` in CI (271 tests; the runner has no Vulkan headers and no OpenCL, so those backends are not built there). The job blocks.
- Done: a hardware run on Windows 10 with an NVIDIA RTX 5070 Ti (MSVC 19.44, driver 595.71). The Vulkan and OpenCL backends pass their tests on the card, and the Windows branch of the OpenCL loader compiles and runs. The run found that destroying the shared Vulkan device from a static destructor never returns while Windows unloads the plug-in. Device state is now released on the last unload action and never from a static destructor.
- Open: Windows on Arm. It means an ARM64EC build (`cmake -A ARM64EC`, cargo target `arm64ec-pc-windows-msvc`), because Resolve's Arm host is an ARM64EC process that scans `Win-arm64x`, `Win-arm64ec`, then `Win64` and cannot load a plain ARM64 DLL. No ARM64EC build has been made. The static C runtime on Windows is undecided, and no binary has been signed through `OFXGRIP_AUTHENTICODE_COMMAND` yet.
- Open: an old-glibc build. The bundle built on Ubuntu 24.04 needs glibc 2.38. A release build belongs on the oldest distribution to support (a `manylinux`-style container).
- Done: no GPU runtime is a load-time dependency. `OpenCLBackend` resolves every OpenCL function from a library opened at run time on every platform, and a plug-in that cannot open it declares no OpenCL render to an OpenCL host. The OpenGL overlay fallback calls through `GlFunctions`, which Linux fills from `libGL.so.1` or `libOpenGL.so.0` at run time. A Linux plug-in needs `libc` and `libm` only, and `scripts/validate-bundle.py` checks that. The Windows path of the OpenCL loader (`OpenCL.dll`) is not compiled in CI, because the runner has no OpenCL headers.
- Done: the disk tier of the inference cache (`InferenceDiskCache`). A file per output is named by the SHA-256 of the cache signature and the source pixels, so an output survives a restart and is never served for other pixels. FxGrip keeps its cache in the document through `FxGripFrameData`; this tier needs no document state. It is off until an effect sets a byte limit.
- Open: a Wraz server backend over HTTP, and interactive renders that return before the model finishes. The SHA-256 in `Digest` is portable code at about 200 MB/s; the CPU's SHA instructions would cut the disk tier's lookup cost.
- Done: a first live run in Natron 2.5 on the Windows machine (2026-11-19, headless `NatronRenderer`). Gain, Spot, and HostDump load, describe with no rejected property, show their parameters, and render correct pixels on the CPU; Spot's Vulkan accelerator matches its CPU render; Natron quits cleanly with the Vulkan device open. Natron offers no OpenCL or CUDA render. The run found two defects, both fixed: HostDump read integer ranges as doubles, which Natron's typed properties refuse, and the CPU sampler read a pixel center one unit in the last place off, which the mini host's bit-exact test shows. The 254 seen for 255 in Natron's 8-bit PNG was the writer's dither: a plain white frame with no OfxGrip node gives the same mix (retest 2026-11-22), so an 8-bit Natron write cannot check exact values.
- Open: live hosts. The Spot overlay in Natron's GUI and every check in Resolve on Windows are not done. No Linux machine with Resolve is known; no OpenFX host ships for Arm Linux.

## 4. Layout

```
OfxGrip/
  CMakeLists.txt  CMakePresets.json  version.txt
  AGENTS.md (CLAUDE.md includes it)  README.md  CONTRIBUTING.md  SECURITY.md  LICENSE
  Docs/            Plan.md, Parity.md, Architecture.md, Testing.md
  cmake/           OfxGripPlugin.cmake (bundle layout, Info.plist), toolchain helpers
  external/openfx/ vendored OpenFX 1.5.1 C headers (BSD-3) and LICENSE.md
  external/metal-cpp/ Apple's metal-cpp (Apache-2.0)
  external/slang-prelude/ the Slang C++ prelude (Apache-2.0 with LLVM exception)
  kernels/         GripKernel.slang, the D-009 module
  include/ofxgrip/ public headers
    core/          host-neutral: Types, Error, Value, Codec, Plist, Flags, Manifest, ManifestJson,
                   Rules, Events, Extension, HostServices, HostProfile, Quirks, RenderSnapshot,
                   Image, Parameters, MetaManager, Preset, Presets, FrameData, I18n, About, Debug,
                   InstanceTracker, Regression, Kernel* (layout, metadata, tile, values, catalog),
                   Overlay, Licensing, LicensingSeam, LicensingProviders, Watermark, Digest, Inference, InferenceDiskCache,
                   ColorGamut, Timecode, Curve, Path, UrlWhitelist, ValueDictionary, and the framework
                   extensions (Meta, Visibility, Versioning, Analysis, Licensing)
                   (no OFX headers; cmake/OfxGripLayers.cmake lists the tools, which are
                   the GripTruck candidates)
    ofx/           the OpenFX adapter: Suites, PropertySet, Actions, Descriptor, Effect,
                   KernelEffect, InferenceEffect, Interact, GlFunctions, RenderWatermark, Analysis, Plugin, OfxHostServices,
                   ResolveExtensions
    gpu/           KernelEngine, CpuKernelBackend, KernelCpu, KernelColor; MetalBackend, MetalKernelBackend,
                   MetalWatermark (macOS); OpenCLBackend, OpenCLWatermark; VulkanBackend,
                   VulkanKernelBackend; CudaDriver, CudaKernelBackend, CudaWatermark
    inference/     InferKitBackend, the adapter over InferKit's C interface
    c/             ofxgrip_c.h, the C contract
  src/             implementation, same split (src/c holds the contract)
  rust/            the Rust workspace: ofxgrip-sys, ofxgrip, examples/gain-rs
  minihost/        the headless OFX host library and `ofxgrip-minihost` CLI
  plugins/         HostDump (probe), Gain (sample), Spot (kernel sample)
  tests/           GoogleTest: unit tests per header, GPU backend and kernel tests, inference
                   tests, mini-host integration tests, artifact tests
  scripts/         install-bundle.sh, validate-bundle.py, coverage.sh, ofxgrip-slang.sh
  .github/         CI workflows
  local/           reference clones (ignored)
```

`core/` never includes an OpenFX header. `ofx/` never contains effect logic. The author touches the
`Effect` base, the manifest, and the kernels.

## 5. Interfaces that shape the port

- **Manifest**: `EffectManifest { identity (ofxId, uuid, name, grouping, kind), version {major, minor}, deprecatedMajors, capabilities (tiles, multiResolution, renderScale, depths, gpu, cpuFallback, threadSafety, temporalAccess), clips, parameters, migrations }`. `ParameterSpec { id, key, type, label, hint, parent, defaults, range, displayRange, hostFlags, appFlags, options[{key,label}], tags, meta, visibleWhen, enabledWhen, hosts }`. Validation checks ID and key uniqueness, the reserved range 9991 to 9999, option-key stability, and host limits.
- **Events**: lifecycle `Load, Describe, DescribeInContext, CreateInstance, AddedToDocument, Properties, AddParameters, FinishSetup, BeginInstanceChanged, InstanceChanged, EndInstanceChanged, ParameterClicked, Flush, SyncPrivateData, BuildSnapshot, RegionOfDefinition, RegionsOfInterest, FramesNeeded, ClipPreferences, IsIdentity, BeginSequenceRender, Render, EndSequenceRender, PurgeCaches, DestroyInstance, Unload`; API traffic `ParameterAddPre, ParameterAdd, GetValue, SetValuePre, SetValue, GetLabel, SetLabelPre, SetLabel, GetFlags, SetFlagsPre, SetFlags, SetOptionsPre, SetOptions`. Payloads are mutable structs; an observer sets `error` to veto or `result` to override.
- **HostServices**: `Identity`, `HostProfile`, `ParameterService` (typed get and set at time, flags, label, options, keyframes, `canWrite(phase)`), `EditScope`, `TimeService`, `ImageService`, `PersistenceService` (keyed blobs), `FeedbackService` (message, persistent message, progress, abort), `ThreadingService`, `LogService`. Each service carries a phase-validity table checked in debug builds.
- **RenderSnapshot**: immutable; `values` by parameter ID, `time`, `frameRate`, `renderScale`, `field`, `draft`, `projectSize`, `pixelAspect`, `colourspace` (for a colour-managed effect), `license`. Codec: a versioned little-endian tag-length-value stream, the same bytes on every platform.
- **Quirks**: `enum class Quirk` with one case per registry key; `HostProfile::has(Quirk)` resolves name prefix and version range from a compiled table, then probed capabilities override.

## 6. Full Check

The Full Check must pass before a commit.

1. Configure and build with the `debug` preset (macOS arm64).
2. `ctest` in that build: unit tests, mini-host integration tests, artifact tests.
3. Build and test the `asan-ubsan` preset. Build and test the `tsan` preset (the concurrent-render stress tests run here).
4. Build the x86_64 slice (`-DCMAKE_OSX_ARCHITECTURES=x86_64`) and run its tests under Rosetta.
5. Coverage with the `coverage` preset at or above the gate in `CMakeLists.txt` (`OFXGRIP_COVERAGE_MIN`). The gate covers the product code (core, adapter, plug-ins); the mini host is reported separately. Phase 0 set the gate at 80% (measured 84%); phase 1 raises it to 85% (measured 88.7% on 2026-10-14); it rises to 90% as the tests grow, toward the developer's goal of complete coverage.
6. `scripts/validate-bundle.py` on every built bundle.

CI runs the same steps on `macos-26` and the build-and-test subset on `ubuntu-24.04` and
`windows-2025`. Every job blocks. The Linux build is also checked locally in a Lima virtual machine
(`Docs/Testing.md`) when a change touches platform code.

## 7. Open items for the developer

| Item | Needed |
| --- | --- |
| The Rust crates live under `rust/` in this repository; a separate repository is a later choice | Decided for now |
| metal-cpp: approved and vendored under `external/metal-cpp`; the Metal backend is built | Done |
| Slang compiler (`slangc`): optional at build time (`OFXGRIP_SLANGC`); generated sources are checked in | Done |
| Windows and Linux machines with Resolve for live tests | Phase 4, open |
| A pinned CUDA toolkit on the Windows machine, for PTX that older drivers load | Done: CUDA 12.8 beside 13.5 |
| The Vulkan headers: found on the build machine today; vendoring them makes every build carry the Vulkan backend | Open |
| Licensing providers per store (FxFactory, key server); the built-ins are store-neutral | Open, D-010 |
| CUDA and Vulkan kernel backends | Built; Vulkan verified on two drivers, CUDA on an RTX 5070 Ti with the checked-in PTX |
| Natron as a second free OFX host | Phase 4 |
| Computer use (or the developer driving Resolve) for the per-page probes | Edit and Fusion pages driven through menu scripts and background input; a Color-page node needs a drag |
