# AGENTS.md

## Project Overview

**OfxGrip** is a C++20 framework for OpenFX image-effect plug-ins. It is the OpenFX counterpart of
FxGrip (`../FxGrip`, the Objective-C FxPlug framework) and gives DaVinci Resolve, Fusion, Nuke, and
Natron plug-ins what FxGrip gives Final Cut Pro and Motion plug-ins: a declarative effect manifest, a
parameter model with tags and meta, an extension bus with lifecycle and API-traffic events, an
immutable render snapshot, presets, a host quirks registry, and a headless test host. It targets
macOS, Windows, and Linux. DaVinci Resolve 21.1.1 free is the live test host on the development Mac.

The plan is `Docs/Plan.md`. The design inputs are in `../Research/` (decisions, comparison, host
quirks registry). `Docs/Architecture.md` describes the layering.

## Build & Test Commands

OfxGrip builds with CMake 3.24 or later and a C++20 compiler (AppleClang 15+, Clang 16+, GCC 12+,
MSVC 19.36+). `CMakePresets.json` defines the configurations.

```bash
# Configure and build (macOS arm64, Debug)
cmake --preset debug
cmake --build --preset debug

# Run every test (unit, mini-host integration, artifact)
ctest --preset debug

# AddressSanitizer + UndefinedBehaviorSanitizer
cmake --preset asan-ubsan && cmake --build --preset asan-ubsan && ctest --preset asan-ubsan

# ThreadSanitizer (the concurrent-render stress tests run here)
cmake --preset tsan && cmake --build --preset tsan && ctest --preset tsan

# x86_64 slice under Rosetta
cmake --preset x86_64 && cmake --build --preset x86_64 && ctest --preset x86_64

# Coverage (clang source-based); prints a report and fails under OFXGRIP_COVERAGE_MIN
cmake --preset coverage && cmake --build --preset coverage && ctest --preset coverage && scripts/coverage.sh build/coverage

# Validate every built bundle
python3 scripts/validate-bundle.py build/debug/plugins
```

### Full Check (required before commit)

Code is commit-ready only when every check below passes.

1. `debug` build and `ctest` on macOS arm64
2. `asan-ubsan` build and `ctest`
3. `tsan` build and `ctest`
4. `x86_64` build and `ctest` under Rosetta
5. `coverage` at or above `OFXGRIP_COVERAGE_MIN`
6. `scripts/validate-bundle.py` on the built bundles
7. The debug build once with `-DOFXGRIP_BUILD_RUST=ON` (cargo build, `cargo test -p ofxgrip`, and
   the Rust bundle through the mini host), when the change touches the C contract or `rust/`

CI also builds and tests on Linux (`ubuntu-24.04`) and on Windows (`windows-2025`, MSVC). Both
jobs block. Read the CI run after every push. The CI runners have no GPU, so a change to a GPU
backend or to plug-in loading is also tested on the Windows machine with an NVIDIA card
(`Docs/Testing.md`). A change to platform code, a GPU
backend, or the build files is also built and tested with GCC in the local Linux virtual machine
before a commit:

```bash
limactl shell ofxgrip -- bash -lc 'cmake -S /Users/user/Code/EveryGrip/OfxGrip -B ~/b/debug -G Ninja -DCMAKE_BUILD_TYPE=Debug && cmake --build ~/b/debug && cd ~/b/debug && ctest'
```

`Docs/Testing.md` describes the machine and the software Vulkan and OpenCL drivers in it.

Test programs link `ofxgrip_test_main` (`tests/TestMain.cpp`), never `GTest::gtest_main`. Its
`main` points the log, support, and cache folders into the build directory, so a test never
reads or writes the developer's own OfxGrip folders. A test program with its own `main` calls
`ofxgrip::testing::useBuildTreeFolders` first. A test names a temporary folder with
`ofxgrip::testing::currentTestTag()`, because ctest runs tests in parallel processes.

### Live host

Resolve loads bundles from `/Library/OFX/Plugins`. `scripts/install-bundle.sh <bundle>` copies a built
bundle there (a copy, never a symlink: Q-RESOLVE-025). Resolve caches descriptors in
`~/Library/Application Support/Blackmagic Design/DaVinci Resolve/OFXPluginCacheV2.xml`; bump the plug-in version or delete the cache when a descriptor changes
(Q-RESOLVE-026). The `HostDump` probe writes its log to `~/Library/Logs/OfxGrip/`.

## Dependencies

- The OpenFX 1.5.1 C headers, vendored under `external/openfx/` (BSD-3-Clause).
- GoogleTest and nlohmann/json, fetched by CMake at configure time with pinned versions.
- Apple's metal-cpp, vendored under `external/metal-cpp/` (Apache-2.0), for the Metal backend.
- No host SDK beyond the headers. Metal is reached through metal-cpp, and exactly one
  translation unit (`src/gpu/MetalCppImpl.cpp`) defines its private implementation. The only
  Objective-C is the Mac module (`src/mac/`, the `ofxgrip_mac` library): Objective-C++ under
  ARC that calls Apple frameworks (Vision, SceneKit, AppKit, Security) for the Mac seams of the tools and defines no Objective-C
  class, because every OpenFX bundle in a host shares one class table. An Objective-C class
  compiles into each bundle under the bundle's prefix (`ofxgrip_add_plugin` `MAC_CLASSES`,
  `OfxGripClassNames.h`, `MacClassNames.hpp`). Windows links the
  Imaging Component (`windowscodecs`) for the lossy codecs, and Direct2D, DirectWrite, the
  Desktop Window Manager, and the common controls for the plug-in's window.
- Optional: the Vulkan headers on the build machine build the Vulkan backend
  (`OFXGRIP_VULKAN_INCLUDE_DIR`, `VULKAN_SDK`, or a system package), and the OpenCL headers
  build the OpenCL backend on Linux and Windows (`OFXGRIP_OPENCL_INCLUDE_DIR` or a system
  package). The OpenCL library, the Vulkan loader, the CUDA driver, InferKit, and
  `FxFactory.framework` on macOS are opened at run time and are never linked. So is OpenGL on Linux, through `GlFunctions`, with no OpenGL
  header, and so are fontconfig, FreeType, zlib, and liblzma on Linux, with their interfaces declared in
  the source, and so are AVFoundation on macOS and Media Foundation on Windows, at the first preview
  movie. The CUDA backend declares the driver's interface itself (`CudaDriver.hpp`) and
  includes no NVIDIA header.

The reference repositories under `local/` are concept-only (D-001). Never copy, port, or closely
paraphrase their code. The official OpenFX headers are a separate case.

## Project Structure

The layers from the lowest to the highest (`Docs/Layering.md`):

- `include/ofxgrip/core/` — the tools, host-neutral headers with no OpenFX include: `Types`, `Error`,
  `Value`, `Codec`, `Plist`, `ParameterType`, `Rules`, `Services`, `Uuid`, `Image`, `FrameData`, `SharedFile`,
  `StringTable`, `FolderWatcher`, `FontCatalog`, `TextImage`, `Divider`, `Gradient`, `Histogram`,
  `MacClassNames`, `NativeWindow`, `ColorPicker`, `InstanceWindow`, `ViewContent`, `CurveEditor`, `CurveSetEditor`, `GradientEditor`,
  `HistogramEditor`, `LiveImage`, `TrackerOptionsEditor`, `MediaView`, `MediaFile`, `TextSearch`, `TileBrowser`, object tracking (`ObjectTracker`,
  `ObjectTrackerData`), Space (`SpaceMath`, `SpaceMotion`, `ParticleInteraction`, `ParticleSystem`,
  `SimulationStore`, `Fmm`, `InteractionField`, `Scene`, `SceneEngine`, `ParticleEmitter`), the kernel contract
  (`KernelLayout`, `KernelMetadata`, `KernelGeometry`, `KernelTile`, `KernelValues`, `KernelCatalog`), the overlay model
  (`Overlay`, `OverlayPath`, `OverlayPoint`), licensing (`LicensingSeam`, `LicensingProviders`, `Watermark`,
  `Digest`), the inference seam (`Inference`, `InferenceDiskCache`), the value and math modules ported from
  FxGrip (`ColorGamut`, `Timecode`, `Curve`, `Path`, `UrlWhitelist`, `ValueDictionary`,
  `CustomInterpolation`, `FlatType`), the compressed image (`ImageCompression`, `CompressedImage`), and the instance
  channel (`InstanceChannel`). They are the GripTruck candidates.
- The stores, also in `core/`: `StoreProviders`, `FxFactoryLicensing`, `StoreKitLicensing`,
  `StoreKitTransaction`. `cmake/OfxGripLayers.cmake` lists the tools and the stores.
- `include/ofxgrip/ofx/` — the native layer, in one folder per part:
  - `api/` — `Suites`, `PropertySet`, `Actions`, suite wrappers, property keys, names, `ResolveExtensions`.
  - `host/` — `HostProfile`, `Quirks`, the host probe.
  - `effect/` — `ImageEffect`, `Registration`, `PluginRegistry`, the descriptors, `ParamSet`,
    `RenderSnapshot`, `RenderFrame`, `RenderWatermark`, `RenderComposite`, `RenderLiveImage`, the instance objects.
  - `archetypes/` — the base classes: `FilterEffect`, `GeneratorEffect`, `TransitionEffect`,
    `RetimerEffect`, `TransformEffect`, `MultiPlaneEffect`, `KernelImageEffect`
    (with the generator and the transition), `InferenceImageEffect`
    (with the generator and the sequence effect), `SpaceImageEffect`. The adapter's effects use the same
    objects under them: `KernelProgram`, `InferencePass`, `InferenceClip`, `SpaceStage`.
  - `components/` — `Component`, `Priority`, and the blocks: `MaskMix`, `Unpremultiply`, `ChannelSelect`,
    `ColorSpaceMenu`, `FontMenu`, `GeneratorExtent`, `TransformParameters`, `Shutter`. `interact/` — `OverlayInteract`, `GlFunctions`, `PointerButtons`.
  - `ext/` — one module per host (`Resolve`, `Nuke`, `Natron`), and `ChannelNudge`.
  - `features/` — `Versioning`, `Visibility`, `About`, `Debug`, `InstanceTracker`, `Localization`, `Analysis`,
    `PhysicsBake`, `SceneCapture`, `Licensing`, `EffectWindow`.
- `include/ofxgrip/adapters/fxgrip/` — the FxGrip adapter, in namespace `ofxgrip::fxgrip`: `Effect`, `Plugin`,
  `Manifest`, `ManifestJson`, `Flags`, `Descriptor`, `Events`, `Extension`, `ParameterExtension`,
  `HostServices`, `OfxHostServices`, `Parameters`, `MetaManager`, `MetaExtension`, `Preset`, `Presets`,
  `ChannelRelay`, `Regression`, `Telemetry`, `WindowExtension`, `KernelManifest`, `ObjectTrackerAnalysis`,
  `KernelEffect`, `SpaceEffect`, `InferenceEffect`, `InferenceGenerator`, `InferenceVideoEffect`, and the
  manifest records and former names of the native features.
- `include/ofxgrip/adapters/aegrip/` — the AEGrip adapter, in namespace `ofxgrip::aegrip`: `Effect`,
  `EffectDescriptor`, `Parameters`, `ParamEdit`, `PreRender`, `RenderSnapshot`, `RenderFrame`, `FrameKernel`, `FrameStage`,
  `EffectControl`, `Instance`, `InstanceState`, `HostProfile`, `LayerGrid`, `EntryPoint`, and the value types.
  `CoreNames` puts the names of the tools into the namespace.
  `Namespace.hpp` names the AEGrip commit it follows. No Adobe file, type name, or constant enters it.
  Its features (`About`, `Licensing`, `FontMenu`, `Channel`, `Analysis`, `Inference`, `Space`, and more) are in `features/`.
- A header at `core/` or at the top of `ofx/` that says "The former place of" is a forwarding header. It
  stays for one minor release. The library includes none of them, and tests may.
- `include/ofxgrip/c/ofxgrip_c.h`, `src/c/` — the C contract. It is additive: a point release adds
  functions and never changes or removes one.
- `rust/` — the Cargo workspace: `ofxgrip-sys` (raw bindings; links `OFXGRIP_BUILD_DIR` or builds
  the libraries with the `cmake` crate), `ofxgrip` (the safe API), `examples/gain-rs`. CMake builds
  and packages it with `-DOFXGRIP_BUILD_RUST=ON`.
- `include/ofxgrip/gpu/` — the GPU backends: `MetalBackend` and `MetalKernelBackend` (macOS),
  `OpenCLBackend` and `OpenCLKernelBackend`, `VulkanBackend` and `VulkanKernelBackend` (OfxGrip's own device, an
  accelerator for CPU frames), `CudaDriver` and `CudaKernelBackend` (the driver API, resolved at
  run time), the kernel engine (`KernelEngine`, `CpuKernelBackend`, `KernelCpu`), the
  colourspace conversion around a kernel (`KernelColor`), the Space scene renderer
  (`KernelScene`), the
  watermarks (`MetalWatermark`, `OpenCLWatermark`, `CudaWatermark`), and the live image copies
  (`MetalLiveImage`, `OpenCLLiveImage`, `CudaLiveImage`). Opaque handles only; no
  Metal, OpenCL, Vulkan, or CUDA header is included from a public header.
- `include/ofxgrip/inference/` — `InferKitBackend`, the inference backend over InferKit's C
  interface.
- `kernels/` — `GripKernel.slang`, OfxGrip's copy of the D-009 kernel module, and the
  kernels the kernels library embeds with their generated outputs: `GripColorConvert.slang`, the
  colourspace conversion; `GripScene.slang`, the Space scene renderer; `GripPixelStage.slang` and
  `GripResample.slang`, the stages the blocks and the archetypes draw with. A change of `GripTile`
  regenerates all of them.
- `external/slang-prelude/` — the Slang C++ prelude the CPU backend compiles emitted kernels
  against, and the Slang CUDA prelude `nvcc` compiles a kernel's PTX against (Apache-2.0 with
  LLVM exception).
- `src/core/`, `src/ofx/`, `src/adapters/`, `src/gpu/`, `src/inference/` — implementations, same split.
- `src/mac/` — the Mac module (`ofxgrip_mac`): Objective-C++ behind the Mac seams of the tools,
  linked into them on macOS. The Mac sources of the stores are here too and build into
  `ofxgrip_stores`.
- `src/win/` — the Windows window and view behind the `NativeWindow` and `ViewContent` seams, and the media
  reader behind `MediaFile`, built
  into `ofxgrip_tools` on Windows.
- `minihost/` — the headless OFX host (library and `ofxgrip-minihost` CLI).
- `plugins/` — `HostDump` (probe), `Gain` (sample), `Checker` (the sample generator), `Soften` (the
  AEGrip sample), and `Spot` (the Slang kernel sample with an overlay and a trial license), each built
  into an `.ofx.bundle`.
- `tests/core/`, `tests/ofx/`, `tests/gpu/`, `tests/inference/`, `tests/c/`, `tests/aegrip/`,
  `tests/integration/` — GoogleTest. Test files mirror
  the header they cover: `ManifestTests.cpp` covers `Manifest.hpp`. `tests/core/FakeServices.hpp`
  holds the in-memory host services the host-free tests share.
- `tests/baseline/` — the baseline of `Docs/Layering.md` step 1: test plug-ins, their records under
  every host profile (`records/`), and saved projects (`projects/`). A change in a record is a
  change in behavior; `Docs/Testing.md` says when to record again. A saved project is never
  rewritten.
- `cmake/` — `OfxGripPlugin.cmake` (bundle layout, `Info.plist`), `OfxGripKernels.cmake`
  (`ofxgrip_add_kernels`: checked-in slangc outputs embedded through `KernelAdapter.cpp.in`),
  `OfxGripLayers.cmake` and `OfxGripCheckLayers.cmake` (the layer lists and the include check),
  sanitizer and coverage helpers.
- `scripts/` — `install-bundle.sh`, `validate-bundle.py`, `coverage.sh`, `ofxgrip-slang.sh`
  (regenerates a kernel's Metal, C++, SPIR-V, and CUDA outputs and reflection JSON with
  `slangc`, and the PTX with `nvcc`).
- `Docs/` — `Plan.md`, `Parity.md`, `SpacePlan.md`, `Architecture.md`, `Layering.md`, `Testing.md`.
- `external/openfx/`, `external/metal-cpp/`, `external/slang-prelude/` — vendored headers and
  licenses.

Rules of the layering:

- `core/` never includes an OpenFX header.
- A file includes only its own layer and the layers below it. The build fails otherwise. Add a new tool
  or store to `cmake/OfxGripLayers.cmake`. A file in another folder belongs to the folder's layer.
- An adapter includes only public headers of the native layer, and no other adapter.
- Only `StoreProviders.cpp` includes a store provider (D-010).
- `ofx/` never contains effect logic.
- Effect code asks `HostProfile::has(Quirk)` for host behavior, never for a host name.
- Every parameter read and write goes through `ParamSet` (an `Effect` uses `ParameterService`, which does),
  so its observers run and the API-traffic events fire.
- Render reads only the `RenderSnapshot` and the images handed to it. It mutates no instance state.
- A kernel's generated sources (`<name>.metal`, `<name>.cpp`, `<name>.spv`, `<name>.cu`, the
  `.json` layouts, and `<name>.ptx` when an NVIDIA toolchain built it) are checked in beside the
  `.slang`. Regenerate with `scripts/ofxgrip-slang.sh` (or configure with
  `-DOFXGRIP_SLANGC=<path>`) after editing a `.slang`; the build embeds the checked-in files
  and never requires `slangc`. A `<name>.cl` is written by hand: edit it with its `.slang`.
- The licensing status an instance renders under comes from the snapshot's license state; the
  watermark goes on after `render()` in the adapter, on CPU, Metal, OpenCL, and CUDA frames.
- A GPU runtime that may be absent on a user's machine (the OpenCL library, the Vulkan loader,
  the CUDA driver, InferKit, and OpenGL on Linux) is opened at run time, never linked. Its
  absence makes the backend unavailable. `scripts/validate-bundle.py` fails a Linux bundle that
  lists one among its load-time dependencies.
- No static destructor calls a GPU driver: it would run while the operating system unloads the
  plug-in, and the driver can wait forever (the NVIDIA Vulkan driver does on Windows). Shared
  device state lives in an object that is never destroyed, and a backend releases it in
  `KernelBackend::releaseDeviceState`, which the adapter calls on the last unload action.
- A model runs on an `InferenceRunner` thread. The render thread waits, polls the host's abort,
  and reads the instance's `InferenceCache`. That cache serves a frame's output only to a render whose
  source has the same pixels (`pixelFingerprint`). The disk tier (`InferenceDiskCache`) keys an output
  by the signature and the source pixels, never by a frame number or an instance.
- A Metal render encodes on the host's queue and commits without waiting. The only process-wide
  state on a render path is the backend's cache of immutable pipelines and reusable scratch
  buffers, under a mutex.

## Code Conventions

- C++20. Headers are `.hpp`, sources `.cpp`. One class or one subject per header.
- Namespace `ofxgrip`, with the versioned inline namespace `v0` declared by `OFXGRIP_NAMESPACE_BEGIN`
  and `OFXGRIP_NAMESPACE_END` in `Types.hpp`. The FxGrip adapter is in `ofxgrip::fxgrip`, declared by
  `OFXGRIP_FXGRIP_NAMESPACE_BEGIN` and `OFXGRIP_FXGRIP_NAMESPACE_END` in its `Namespace.hpp`. The AEGrip
  adapter is in `ofxgrip::aegrip`, with macros of the same form. Hidden visibility and static linking: the library is linked into each plug-in binary.
- Types and functions are PascalCase and camelCase. Member data ends in an underscore. Constants
  start with `k`. Enums are `enum class`.
- `if` statements always use a block (`{}`), never a single-line body.
- Guard clauses over nested conditionals.
- No exceptions cross the C boundary. Every OFX entry point has exactly one catch boundary that
  maps to an `OfxStatus`. Unknown actions answer `kOfxStatReplyDefault`.
- Errors are `Error` values with a code, a user message, a developer message, and context tags.
  Cancellation is a separate outcome, never an error.
- No process-wide mutable globals on render paths, apart from the GPU backends' pipeline, module,
  and scratch caches, and the codec table (`ImageCodecs`), which a provider writes when its binary
  loads. No environment variables at render time.
- Document the introducing version on new public types and functions.
- **Backward compatibility** — point releases stay backward compatible. Minor releases may break
  before 1.0, but minimize the breaks.

## Code Comments

The bar for a comment is high. Code explains itself through naming and structure; comments are for
what the code cannot express.

- Use `/*! ... */` blocks (Doxygen) on public types, functions, and members. Put multi-sentence
  rationale in a `@discussion`-style paragraph after `@brief`.
- Write an inline `//` comment only for something non-obvious: a subtle invariant, an external
  constraint or host quirk (cite the registry ID, for example `Q-RESOLVE-004`), or a deliberate
  omission a maintainer might otherwise "fix".
- Do not narrate what the code does, restate the name, or leave historical justifications.
- The same bar applies to tests: the test name describes intent.

## Documentation Style (enforced)

Documentation is written in direct technical statements. American English. Present tense. Clear,
thorough, easy to comprehend, brief, timeless, integrated.

Banned constructions:

- Antithesis ("not merely X, it Ys", "rather than X, it Ys"). State what it does, once.
- Em-dash dramatic asides. Use a period or a plain clause.
- Editorializing and filler.
- Rule-of-three rhetorical lists and build-up sentences. One fact per sentence.

Prefer subject–verb–object declaratives and bullet lists of `condition → result`.

## Adding New Source Files

1. Add the header under the folder of its layer in `include/ofxgrip/` and the source
   under the matching `src/` folder. Add both to the target's source list in `src/CMakeLists.txt`.
2. Add a test file under the matching `tests/` folder and to `tests/CMakeLists.txt`.
3. A `core/` header includes only standard headers and other `core/` headers.

## Git Workflow

Several agent sessions may work on the EveryGrip checkouts at once. Work in the OfxGrip checkout or
in a detached worktree, and commit directly on `main`. No feature branches, pull requests, or merges.

1. Run the Full Check.
2. Commit with a message that states the change. No Claude attribution lines.
3. `git push origin HEAD:main`. A rejected push → `git fetch && git rebase origin/main`, re-run the
   affected tests, push again.

The developer approves commits and pushes in advance (2026-12-05). A session commits and pushes
once the Full Check passes, and reads the CI run after the push.

## Safeguards (Anti-Patterns)

- **NEVER** run `git clone/mv/restore/rm/branch/merge/rebase/reset/pull` without developer approval first.
  Commits and pushes are approved in advance (Git Workflow).
- **NEVER** run `rm` on any path without developer approval first.
- **NEVER** erase or overwrite files for the task of unit testing.
- **NEVER** delete a file or folder until its associated task is completely finished.
- **NEVER** add Claude attribution (a `Co-Authored-By: Claude` trailer or a "Generated with Claude Code" line) to any commit, tag, or pull request.
