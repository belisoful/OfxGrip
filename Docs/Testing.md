# Testing OfxGrip

Date: 2026-10-15.

The layers of the tests, as `Research/Comparison.md` §3.16 and D-004 lay them out.

| Layer | Where | What it covers |
| --- | --- | --- |
| Host-free unit tests | `tests/core/` | The tools, and the parts of the native layer and the FxGrip adapter that need no OpenFX header: types, errors, values, the byte codec, the plist codec, flags, manifest and JSON (target presets, rules, presets, About), the event bus, extensions, the host profile and quirk table, the snapshot codec, images and bands, the meta manager, the rule language, the parameter model, presets and the presets control, frame data and analysis, I18N, the menus, the instance tracker, the regression checks, the kernel contract (layout JSON, metadata block, tile maps, value packing, the catalog's resolution), the overlay parts and composites over a recording draw kit, the digests against the published vectors, the watermark's glyphs, placement, and composite, licensing (statuses, entitlements, the registry, the built-in providers, the extension's status, snapshot, menu, version gate, and update window), and the framework extensions over `FakeServices.hpp` |
| C contract tests | `tests/c/` | A manifest built through the C API and an effect whose behavior is a C callback table, driven through the mini host |
| Rust tests | `rust/` (`cargo test -p ofxgrip`, run by ctest as `rust.cargo_test` when `OFXGRIP_BUILD_RUST` is on) | The safe crate: manifest building and serialization, registration, enum conversions |
| GPU backend tests | `tests/gpu/` | The Metal backend on the system default device: compile, cache, dispatch, blit copy and fill, the scratch pool, error paths (macOS). The kernel engine (`ofxgrip_kernel_tests`): the CPU backend over the embedded fixture kernels, every binding mode of `GripInspect`, and the Metal backend compared against the CPU backend per depth and mode (the conformance suite). The Vulkan backend and the CUDA backend in the same binary: the Vulkan device, jobs, and conformance against the CPU backend; the CUDA backend against a fake driver; the OpenCL kernel backend and its color conversion against the CPU backend, per depth, layout, and window. The OpenCL backend (`ofxgrip_opencl_tests`): the run-time library probe, programs, buffers, fills, dispatch. Each is skipped without a device. A machine without OpenCL (`ofxgrip_opencl_absent_tests`): the program names a missing library through `OFXGRIP_OPENCL_LIBRARY`, the backend reports itself unavailable, and the Gain bundle declares no OpenCL render to an OpenCL host and renders CPU frames |
| Inference tests | `tests/core/InferenceTests.cpp`, `tests/core/InferenceDiskCacheTests.cpp`, `tests/ofx/InferenceEffectTests.cpp`, `tests/inference/` | The seam (passthrough, cache, runner, conversion), the disk tier (keys, the file codec, damaged files, the byte limit, an unwritable folder), the effect template through the mini host with and without the disk tier, and the InferKit adapter against a stand-in library |
| Native layer and adapter tests | `tests/ofx/` | Action decoding, property sets, descriptor lowering, and the whole adapter driven in process: the blocks, the archetypes, and the Nuke and Natron modules on CPU, Metal, OpenCL, and CUDA frames; the mini host's CUDA frames over a fake driver; a test effect registered with the `PluginRegistry` and run through the mini host (lifecycle events, parameter service and phases, persistence, snapshots, tiled and threaded render, identity, the Resolve profile's quirk paths, the overlay interact through the draw suite and the OpenGL fallback, the OpenGL kit's calls against a recording `GlFunctions` table, licensing through the framework parameters and the watermark on CPU, Metal, and OpenCL frames) |
| AEGrip adapter tests | `tests/aegrip/` (`ofxgrip_aegrip_tests`) | Declarations and their problems, exact times, rectangles and the layer grid, instance data, and pre-render over a host that answers from a table; then whole effects through the mini host: parameters and clips, values, regions, frames, saved data, changes, overlays, failures, and frames on the CPU and each GPU; then each feature of `adapters/aegrip/features` and the editors in a panel |
| Baseline | `tests/baseline/` (`ofxgrip_baseline_tests`) | What thirteen test plug-ins declare, do, save, and render under every host profile, compared with checked-in records |
| Artifact and bundle tests | `tests/integration/`, `scripts/validate-bundle.py` | The built `OfxGripGain`, `OfxGripChecker`, `OfxGripHostDump`, `OfxGripSoften`, and `OfxGripSpot` bundles and the `OfxGripNativeProbe`, `OfxGripCurvesProbe`, and `OfxGripViewsProbe` test bundles loaded with `dlopen`, described, and rendered across depths, tiles, threads, and profiles, on CPU frames and on Metal and OpenCL frames (compared per pixel); the Rust `OfxGripGainRs` bundle when `OFXGRIP_BUILD_RUST` is on; bundle layout, `Info.plist`, exports, architectures, and on Linux no GPU runtime among the load-time dependencies |
| Kernel files | `tests/integration/KernelFilesTest.cmake`, `tests/fixtures/kernelfiles/` | A build embeds an optional kernel file (`.ptx`, `.spv`, `.cl`) that was added after the configure step, and drops one that was removed |
| Layers | `tests/link/`, `tests/fixtures/layers/`, `cmake/OfxGripCheckLayers.cmake` | The include check covers every layer. It runs in every build, and once on a fixture that breaks each of its rules. Two programs link the whole of the tools and of the stores with only the layers under them (`Docs/Layering.md`) |
| Live probes | `plugins/HostDump`, `scripts/install-bundle.sh` | Run in DaVinci Resolve; results go into `Research/Host Quirks Registry.md` with host version, OS, and date |

## The mini host

`ofxgrip_minihost` implements the property, parameter, image-effect, memory, multithread, message
(V1 and V2), progress (V1 and V2), timeline, interact, and draw suites, and on request the parametric
and dialog suites. `HostOptions` selects what the host
description says, which suites are withheld, and which deviations it imitates:

| Option | Registry entry |
| --- | --- |
| `clipsAlwaysConnected` | Q-RESOLVE-002 |
| `emptyClipsStateRegion` | Q-RESOLVE-054. No preset sets it |
| `ignoresThreadSafety` | No entry. The host renders on every requested thread, whatever the plug-in declares |
| `threadSuiteDummy` | Q-RESOLVE-003 |
| `paramCopyNoOp` | Q-RESOLVE-006 |
| `messageV2Broken` | Q-RESOLVE-007 |
| `imageScaleAlwaysOne` | Q-RESOLVE-010 |
| `nonConformantInstanceType`, `noPluginHandleOnInstance`, `withheldHostProps` | Q-RESOLVE-014 |
| `renderDespiteIdentity` | Q-RESOLVE-027 |
| `changeInsideParamSet` | Q-RESOLVE-039 |
| `colorPageDropsCreationWrites` | Q-RESOLVE-042, the write during creation only |
| `abortsOnEarlySyncRequest` | Q-RESOLVE-045. Every later action fails |
| `dropsOutsideWrites` | Q-RESOLVE-047. `Instance::copySavedTo` gives what the saved project holds |
| `syncInsideSyncRequest` | Q-RESOLVE-059. It covers a request during `syncPrivateData` only |
| `firstKeyAddsKeyNow` | Q-RESOLVE-048. The first two writes of a first key are lost, and so is the first deletion |
| `destroysEffectBeforeOverlay` | No entry. The order OpenFX leaves open |
| `supportsParametric`, `dialogSuite` | Vend the parametric suite (curves of straight lines that do not animate) and the dialog suite |
| `colourManagementStyle` (empty offers none), `colourspace` | Q-RESOLVE-028 |
| `withheldSuites` | Q-OFX-ANY-002, Q-OFX-ANY-013 |

Presets: `HostOptions::spec()`, `resolve21()`, `nuke()`, `natron()`. The Resolve preset carries
what the registry reports today; the live probes refine it.

`spec()` supports all six contexts. `resolve21()`, `nuke()`, and `natron()` support Filter,
General, Generator, and Transition. The host controls the parameter a context requires:

- `Transition` runs from 0 to 1 over the project's frame range.
- `SourceTime` equals the output time, which is normal speed.
- `Instance::setParam` gives either one another value.

`MiniHost::contextProblems` lists what each described context lacks of the specification's rules: a
required clip that is missing or optional, a further clip that is not optional, a paint brush that
takes more than alpha, and a missing `Transition` or `SourceTime` double. The command-line host
prints each one. `tests/ofx/ContextTests.cpp` renders a transition, a retimer, and a paint effect.

A render through the mini host runs clip preferences, region of definition, is-identity, begin
sequence render, one render action per tile on the requested number of threads, and end sequence
render. Tiles really tile: the output image handed to each render covers only that tile.
The host keeps the plug-in's declared thread safety: one render at a time per instance for
`InstanceSafe`, one in the whole host for `Unsafe`, and one per frame for a plug-in that declines
the host's frame threading. `peakRenders` gives the most render actions that ran at once, for an
instance and for the host.
`Instance::setInputSource` has a function make a clip's image at each request.
`Instance::setInputAt` gives a clip its own image at one frame, which `clipGetImage` returns at
that time on a CPU render. `Instance::framesNeeded` starts each input clip at the render time and
returns the ranges the plug-in writes. On the Resolve preset an unconnected clip has no range
property and refuses the write (Q-RESOLVE-037).

`Instance` also drives the time domain, the output colourspace, the OpenGL context actions, and a
render that states OpenGL. The host makes no OpenGL context, so such a render tests the dispatch only.
`MiniHost::runDialogs` sends the dialog action for each request a plug-in made.

With `RenderRequest::gpu = GpuApi::Metal` on macOS, the mini host uploads the inputs to
`MTLBuffer`s, allocates the output buffer, passes its own command queue in the render arguments,
and reads the output back after the queue drains, as `ofxGPURender.h` describes. `GpuApi::OpenCL`
does the same with `cl_mem` buffers and a `cl_command_queue` on the system default device.
`GpuApi::Cuda` uses `CudaDevice`: the primary context of CUDA device 0, current on every render
thread, frames in device memory, and a stream for a plug-in that declares one. It hands out 32-bit
float RGBA only, which is what the kernel backend writes. A test can set
`HostOptions::cudaDevice` to a device over a driver table of its own. With
`HostOptions::cudaLateInputs` the inputs of a render without a stream arrive a tenth of a second
after it starts, on a stream that the default stream does not wait for (Q-RESOLVE-058). GPU
frames cover the whole window and the render window selects the tile. The request falls back to
CPU frames when the host options or the plug-in descriptor lack the API, or no device exists;
`RenderResult::gpu` says which happened.

When the descriptor declares an overlay interact, `createInstance` creates the interact instance
beside the effect. `Instance::overlayDraw`, `overlayPenDown`, `overlayPenMotion`, `overlayPenUp`,
`overlayKeyDown`, `overlayKeyUp`, and the focus calls dispatch the interact actions; the draw
suite records every call (`drawCalls()`), and `HostOptions::drawSuite = false` (the Nuke and
Natron presets) withholds it so the plug-in takes the OpenGL path.

Every test program points `OFXGRIP_LOG_DIR`, `OFXGRIP_SUPPORT_DIR`, and `OFXGRIP_CACHE_DIR` into
the build directory (`test-logs`, `test-support`, `test-cache`) first thing in `main`
(`tests/TestMain.cpp`), so a test reads and writes none of the developer's own OfxGrip folders,
whether ctest runs it or a person does. A variable the caller already set is kept. The folders
matter to the result: the Spot sample is a 30-day trial that keeps its first-run date in the
support folder, and a test that read a developer's expired trial rendered the unlicensed mark.
A ctest `ENVIRONMENT` property does not carry the three variables, because
`gtest_discover_tests` splits a list value and keeps the first entry only.

ctest runs each test in its own process and several at once. A test that needs a temporary
folder names it with `ofxgrip::testing::currentTestTag()` (`tests/TestEnvironment.hpp`), so no
other test removes it. The tag also differs between build folders, because the Full Check may run
several builds at once.

The mini host's property suite is typed. `propGetDouble` on an int property and `propGetInt` on a
double property answer `kOfxStatErrValue`, which is what Natron 2.5 does, and an instance's
properties keep the types the descriptor stored. A plug-in that reads an integer parameter's
range with `propGetDouble` gets nothing there.

`MiniHost::createInstance` takes a `restore` callback that runs over the instantiated parameters
before the create action, so a test can imitate a host restoring a saved document (the hidden
state parameter, renamed parameters) and exercise migrations.

```bash
build/debug/minihost/ofxgrip-minihost --bundle build/debug/plugins/Gain/OfxGripGain.ofx.bundle \
    --profile resolve21 --width 128 --height 64 --tile 32 --threads 4 --set gain=2 --out /tmp/gain.ppm --dump
```

## The baseline

`ofxgrip_baseline_tests` compares today's behavior with a checked-in record, so the layers of
`Docs/Layering.md` can move without a change that nobody sees. Thirteen test plug-ins
(`tests/baseline/BaselinePlugins.cpp`) cover every parameter type, every framework extension, the
three licensing states, the overlay, observers that change and refuse parameter traffic, and the
kernel, inference, and Space bases. Each runs one scripted session under the `spec`, `resolve21`,
`nuke`, and `natron` profiles.

`records/<plug-in>.txt` holds, per profile:

- the plug-in, context, clip, and parameter descriptor properties
- the parameter IDs, and the loaded extensions with the priority of each event they observe
- the host actions and the bus events in one order, with the values they carry
- what each step changed in the host's parameters, with the saved state decoded into its blobs
- captured and applied presets
- the pixels of each rendered frame
- the opening, render, and save of a saved project

A section equal to the same section under `spec` is written as `= spec`. Pixels are in thousandths
and match within 3, because compilers and processors round differently. Every other line matches
exactly. A random UUID is written as `<uuid>`. The GPU support properties of the kernel and Space
plug-ins are left out, because the machine decides them.

A mismatch prints the first differences and writes the actual record to `baseline/` in the build
folder. When a change in behavior is intended, record again and read the diff of the records:

```bash
build/debug/tests/ofxgrip_baseline_tests --record
```

`projects/` holds the projects this version saved. `--record` writes a project only when the file
is missing. A later version must open these files, so they are never edited or recorded again.
`--folder <path>` runs against another copy of the folder, for a trial.

The baseline does not cover SceneKit frames, whose pixels depend on the macOS version, or GPU
frames, which `tests/gpu/` compares with the CPU backend.

## Sanitizers and coverage

The `asan-ubsan` and `tsan` presets build everything with the sanitizers on and run the same
tests; the tiled multi-threaded renders are the concurrency stress for ThreadSanitizer. Undefined
behavior stops the program, so its test fails. The
`coverage` preset instruments with clang's source-based coverage; `scripts/coverage.sh` merges
the profiles and fails below `OFXGRIP_COVERAGE_MIN`.

## Linux

The Linux build runs in CI on `ubuntu-24.04` and locally in a Lima virtual machine
(`limactl start --name=ofxgrip template://ubuntu-24.04`), which mounts the checkout read-only.
The build tree lives inside the machine:

```bash
limactl shell ofxgrip -- bash -lc 'cmake -S <checkout> -B ~/b/debug -G Ninja -DCMAKE_BUILD_TYPE=Debug && cmake --build ~/b/debug && cd ~/b/debug && ctest'
```

With `libvulkan-dev`, `mesa-vulkan-drivers`, `ocl-icd-opencl-dev`, `pocl-opencl-icd`, and
`libgl1` installed, the Vulkan tests run on Mesa's software driver and the OpenCL tests on
pocl's CPU device, so neither needs a GPU. The build takes the OpenCL headers from
`ocl-icd-opencl-dev` and links no OpenCL or OpenGL library. `libgl1` lets the `GlFunctions`
test resolve the system table; that test is skipped without it. macOS takes a GPU OpenCL device or none: Apple's CPU
device, which an x86_64 process sees under Rosetta, refuses a kernel with a struct argument.

The Windows build runs in CI (`windows-2025`, MSVC) on a runner with no GPU and no OpenCL
headers. A Windows 10 machine with an NVIDIA RTX card runs the same presets on real hardware:
`cmake --preset windows` inside the Visual Studio x64 environment, and a second build with
`-DOFXGRIP_OPENCL_INCLUDE_DIR` set to the CUDA toolkit's `include` folder, which holds
`CL/cl.h`. There the Vulkan and OpenCL tests run on the card. The bundle tests load and unload
real plug-in binaries, which is where a driver call from a static destructor shows up: the test
never returns. The binary's last unload action writes `Unload: the binary's last plug-in released
the GPU device state` to the plug-in's log after the release returns, so a host run shows that
the unload action ran.

Natron 2.5 on that machine loads the bundles from `OFX_PLUGIN_PATH`, and `NatronRenderer -w`
renders a project headless. `NatronRenderer -t` (a Python script) crashes in Natron's own Python
teardown at exit with or without OfxGrip plug-ins, so only project-mode runs count as evidence
of a clean unload.

## Backends without their hardware

- **Vulkan.** `VulkanBackendTests` and the Vulkan cases of `KernelEngineTests` render the fixture
  kernels on whatever device opens (MoltenVK on the development Mac, Mesa's software driver on
  Linux) and compare against the CPU backend in every depth. They skip where no device opens.
  The Spot bundle renders through the accelerator when `OFXGRIP_KERNEL_ACCELERATOR=vulkan`.
- **CUDA.** `CudaBackendTests` drives the backend through a fake driver table that keeps device
  memory, arrays, and texture and surface objects on the host and runs a hook in place of the
  kernel. A copy into the fake's device memory lands when its stream is waited for, so a test
  sees what a render leaves unfinished. The tests prove what the backend binds, launches, stores,
  and releases, on every failure too. They do not prove the pixels a real kernel writes. Three more tests in
  `KernelEngineTests` do, on a real device: they make the primary context of CUDA device 0
  current (`tests/gpu/CudaDeviceContext`), upload frames, and compare the CUDA backend and
  the CUDA watermark with the CPU. They skip without an NVIDIA driver and on a driver older
  than the toolkit that built the PTX. They pass on an RTX 5070 Ti (driver 595.71, CUDA 13.2)
  with the checked-in PTX (2026-11-26).
- **PTX and driver releases.** A driver loads PTX from a toolkit of its own release or an
  older one, and answers `CUDA_ERROR_UNSUPPORTED_PTX_VERSION` to PTX from a newer one. The
  PTX of `nvcc` 13.5 (`.version 9.5`) does not load on a CUDA 13.2 driver. The checked-in PTX
  comes from the CUDA 12.8 toolkit (`.version 8.7`, `-arch=compute_75`), the release Resolve
  21 names as its floor. Rebuild it with that toolkit's `nvcc`, never a newer one.
  `CudaKernelBackend::accepts` compares the two releases, and a kernel effect declares a GPU
  path only where its backend runs and loads every kernel's build.
- **CUDA through a host.** `CudaHostTests` runs the mini host's CUDA render over a fake driver whose
  device memory is on the host: the handles, the context on each thread, the stream, the fallbacks,
  and what a failed call frees. On a machine with an NVIDIA driver, Spot, Soften, and every test on
  the pixel rig (`tests/ofx/PixelRig.hpp`) render their real kernels through the host as well.
- **InferKit.** `InferKitBackendTests` loads a stand-in library that exports InferKit's C
  interface (`tests/fixtures/inferkit`), so the request, every image form of a result, and
  each failure are tested without the engine.

## Live runs

1. Build, then `scripts/install-bundle.sh build/debug/plugins/HostDump/OfxGripHostDump.ofx.bundle`.
2. Start Resolve, add "OfxGrip Host Dump" to a clip on the Edit page, press "Dump instance now",
   scrub, then repeat on the Color and Fusion pages.
3. Read `~/Library/Logs/OfxGrip/com.belisoful.ofxgrip.hostdump.log` and record the results in the
   registry (`Verified on: 21.1.1 free, macOS <version>, <date>`).

### The native test plug-in

`OfxGripNativeProbe` (`tests/integration/NativeProbe`) is an effect on the native layer. The build puts
the bundle in `build/debug/tests/`.

1. `scripts/install-bundle.sh build/debug/tests/OfxGripNativeProbe.ofx.bundle`, then start Resolve.
2. Add "Native Probe" (group OfxGrip Tests) to a clip. A disc in the middle of the image is twice as
   bright, and its handle is at the center of the disc.
3. Drag the handle, change Gain, Radius, Tint, Outside, and Master, and press Reset. Undo once.
4. Save, quit, and reopen. The disc is where it was. Repeat on the Color and Fusion pages.
5. Read `com.belisoful.ofxgrip.test.nativeprobe.log`. `created` states the page, the center, and the
   stamp. The first creation writes the stamp 42, so a reopened effect that states 0 lost the write.
   `drawn` states the project size and the center of a render, once for each combination.
6. Add the effect at Half on the Color page, then switch to Full. The disc is in the middle at once.

### The plug-in window

`OfxGripCurvesProbe` (`tests/integration/CurvesProbe`) opens the plug-in's window with a
`CurveSetEditor`. The build puts the bundle in `build/debug/tests/`.

1. `scripts/install-bundle.sh build/debug/tests/OfxGripCurvesProbe.ofx.bundle`, then start Resolve.
2. Add "Curves Probe" (group OfxGrip Tests) to a clip and press Edit Curves. A window with four strips
   opens above Resolve.
3. Click in the Red strip to add a point, then drag it. On the Color page the thumbnails change on
   release, or during the drag when "Update while dragging" is on. The viewer can change with them or
   at the next move of the playhead. On the Edit page the viewer changes at the next move of the
   playhead (Q-RESOLVE-047).
4. Press Delete with a point selected. The point goes, and the clip in the timeline stays. Then press
   Command-Z and Shift-Command-Z (Control-Z and Control-Y on Windows) in the window. The point comes
   back and goes again, and Resolve's own history does not move. With nothing left to undo in the
   window, one more press changes nothing in Resolve.
5. Resize and close the window, then press the button again. The same curves are shown.
6. Edit a curve, save the project, and open it again. The curve is there.
7. Quit with the window open. Resolve quits without a crash.
8. Read `com.belisoful.ofxgrip.test.curvesprobe.log`. Each edit is one `wrote` line.

Status: run on 2026-12-25 with Resolve 21.1.1 free on macOS and with Resolve 21.2.0 free on
Windows 10, on the Edit page and the Color page. Undo has no step for an edit made in the window, so
an undo takes back the edit before it.

Run on 2026-12-26 with Resolve 21.1.1 free on macOS:

- Fusion page: the viewer changes at once. Undo and Redo in Resolve follow the edit. The curves survive
  a save and a reopen, also with the window open. With "Update while dragging" on, each write of a drag
  is an undo step of its own.
- Color page, with the effect on the clip and the option off: the viewer and the thumbnail keep the old
  picture. The viewer changes at the next move of the playhead.

### The preset pickup

"Curves Probe" 1.1 sets `channelPickup`, so a preset in its inbox applies with no action from the host.

1. Install the bundle and start Resolve. Add "Curves Probe" to a clip on the Edit page, and leave the
   playhead and the parameters alone.
2. Put a message with a `curves` preset in `OfxGrip/Channel/Inbox/<plug-in UUID>/`
   (`ChannelMailbox::enqueue`).
3. The log says `Applied 1 waiting channel preset(s) outside an action`, and an addressed message leaves
   the folder. The picture changes at the next move of the playhead (Q-RESOLVE-047).
4. Repeat on the Color page.
5. Save the project and open it again. The log's `created with` line counts the curves of the preset.
6. Send a preset to every instance, change the curves, save, and open the project again. The message is
   still in the folder, and the saved curves stay. A new message to every instance applies.
7. Quit Resolve with a message for another instance in the folder. Resolve quits without a crash.

Status: run on 2026-12-26 with Resolve 21.1.1 free on macOS, on the Edit page and the Color page, with the
effect on the clip. A preset applied within about a second, also during playback. Undo takes back the edit
before the preset, and the preset stays. On the Fusion page the picture changes at once, Undo and Redo
follow the preset, and the preset survives a save and a reopen. An effect on a node of the Color page
behaves like an effect on the clip.

Run on 2026-12-26 with Resolve 21.2.0 free on Windows 10 (`1938c0f`), on the Edit page and the Color page,
with the effect on the clip and its window never opened. A preset applied within about a second, also during
playback, and the picture followed at the next move of the playhead. The saved curves survived a restart,
and the earlier messages to every instance did not apply again. Resolve quit without a crash with messages
in the folder. Undo and the Fusion page were not part of the run.

In the same build a preset did not apply to an effect that was just added to a node of the Color page. The
messages stayed in the folder and the log had no line. Resolve makes the instances away from its window
thread, so the plug-in had no service window and `postToWindowThread` answered false. After one parameter
change the service window existed, the waiting presets applied, and later presets applied within a second.
Another thread's first post now asks the window thread for the service window. Run again on 2026-12-26 with
`040eb86`: a fresh start, the effect on a new node, and no parameter touched. The service window did not
exist before the first message. The addressed presets and one to every instance applied within about a
second, and the picture followed at the next move of the playhead.

### The other views of the window

`OfxGripViewsProbe` (`tests/integration/ViewsProbe`) shows each remaining view in the plug-in's window.
The build puts the bundle in `build/debug/tests/`.

1. `scripts/install-bundle.sh build/debug/tests/OfxGripViewsProbe.ofx.bundle`, then start Resolve.
2. Add "Views Probe" (group OfxGrip Tests) to a clip. Each button shows its view in the same window, and
   the window grows when the next view needs more room.
3. Gradient: click the ramp to add a stop, change its color, drag it and a midpoint, and press Delete.
   Press Switch Gradient, then move the playhead. The picture takes the gradient's colors.
4. Histogram: the bars show the clip's levels. Drag the markers of RGB and of one channel, and
   double-click a marker to reset it. The picture follows at the next move of the playhead.
5. Tracker: change every row. The status stays at three tracked frames, and the log says `samples 3`
   after each edit.
6. Live Images: move the playhead. Both pictures follow, with their size and depth. Switch to the Color
   page with the window open.
7. Web Page: with `https://example.com/` in Address, the page loads and scrolls.
8. Video: the same address shows the notice for a site off the list. A `file://` address of a movie
   plays in a loop. A YouTube embed address (`https://www.youtube.com/embed/<id>`) plays after a click.
9. Save, quit with the window open, and open the project again. The log's `created` line states the
   stored gradient, levels, and tracker.

"Views Probe Metal" (macOS only) renders on Metal at half brightness and shows the live images of
the source and the output. The log states `First render on metal`.

Status: run on 2026-12-25 with Resolve 21.1.1 free on macOS. A resize by hand was not part of the run.

"Views Probe Metal" ran on 2026-12-26 with the same Resolve, on the Edit page. Both pictures are the
right way up, follow the playhead, and change continuously during playback. Two windows are open at once.
They stay correct on the Color page.

Run on 2026-12-26 with Resolve 21.2.0 free on Windows 10, with steps 1 to 6 and 9, playback with the
live images open, and a resize by hand. The stored gradient, levels, and tracker survive the restart.
The web and video view does not exist on Windows, so steps 7 and 8 show an empty window. The gradient's
ramp, the color sliders, and the histogram's output bar are free of stripes in a window of 360 points
and in one of 1070 points (`ae72ed6`). Two behaviors are intended:

- The live images show the last render of any size. A thumbnail Resolve renders after the viewer's
  frame replaces it until the next render.
- Quitting Resolve with the window open calls `onClosed`, as a close by the user does.

### The examples

The bundles of `OfxGrip-Examples` show every native archetype in a live host.

1. Build the examples and install each bundle with `scripts/install-bundle.sh`.
2. Make a project at 1920 x 1080 with one Fusion clip per effect, and feed each effect a Background tool.
   Set the tool's depth to 32-bit float. Its default is 8-bit, which rounds the source by more than the
   comparison allows.
3. Export a still of each clip and compare it with the values the effect computes. The step of a still
   is 1/1024.
4. Save, quit, open the project again, and compare once more. The first export after opening can show the
   clip before, so export twice.
5. Keep the radius of Soft Focus at 5 or less in a debug build. Resolve gives a frame ten seconds, and
   the frames that wait behind a slow one fail too.

Status: run on 2026-12-26 with Resolve 21.1.1 free on macOS, with debug bundles of `80fc85a`, on Fusion
clips. Exposure, Ramp, Speed, Move, Vignette, Soft Focus, Clouds, Light Leak, VectorScale, and Wipe match
the computed values. Snow draws, and was compared by eye. After a save and a restart, every still but Light
Leak's is identical. The run found two errors. Both are fixed in `853b378`, with tests in the mini host:

- Soft Focus kept drawing an earlier output after its source changed. The memory cache of
  `InferencePass` found a frame by its number and the signature alone. Fusion does not tell an effect that
  the tools before it changed.
- Light Leak drew its source after a restart. `InferenceClip` did not save the clip it made.

Both fixes ran in Resolve on the same day and host, with a debug bundle of `853b378`. Soft Focus follows a
new source color and the return to the first one. Light Leak draws its clip after a save and a restart. The
stills match the computed values. One still after the restart showed the clip before it, and twelve repeated
exports did not.

Speed gets the `SourceTime` of the retimer context in Fusion, so its own Speed parameter is absent there.
VectorScale leaves the color alone, because Resolve has no planes. The Edit and Color pages, a transition
between two clips, and Windows were not part of the run.

### The Resolve baseline

This is the manual half of the baseline. It checks that a project saved in Resolve by the current
plug-ins opens unchanged after the layers move. Record it once, before step 5a, and compare after
steps 5a, 5b, and 5c.

Status: recorded on 2026-12-25 at `524a687` with Resolve 21.1.1 on macOS. `values.txt` lists every
value and marks the ones left at their default. Compared after step 5a at `eb4c7f0` on the same day and
host: the values and the three stills are equal. That comparison opened the project from Resolve's
library, not from the `.drp` file.

Compared after step 5b at `94dea26` on 2026-12-25 on the same host, from Resolve's library: the values
and the three stills are equal, before and after a save, a quit, and a second opening. The same holds
after step 5c at `70b69bb`, compared on the same day and host.

The same step was compared with `524a687` in Resolve 21.2.0 on Windows, with the build fix that follows
`eb4c7f0`, in a separate project: Gain, Spot, and the native test plug-in on the Color page, and the
Checker on the Edit page. The values and the viewer picture are equal, and changed values survive a
save and a restart. The other pages were not part of that run.

Step 5b at `94dea26` was compared with `7ce50a4` in Resolve 21.2.0 on Windows on 2026-12-25: Gain, Spot,
and the native test plug-in on the Color page, and Gain, Spot, and the Checker on the Edit page. The
values that were read and the screen captures are equal, and changed values survive a save and a
restart. No installed plug-in shows the native About menu, the debug menu, localization, analysis, the
physics bake, or the scene, so the live runs of step 5b do not cover them.

Step 5c was compared in Resolve 21.2.0 on Windows on 2026-12-25, with bundles built from `cafaa43`, which
adds only the curve window's undo to `70b69bb`. Gain, Spot, and the native test plug-in on the Color page
and Gain and Spot on the Edit page equal `4d098a5` in every value read and every viewer pixel. The Checker
was compared with a half-size capture of step 5b, at the middle of each cell, and is equal. Changed values
survive a save and a restart. The Fusion page and keyed values were not part of that run.

To record:

1. Install the Gain, Spot, and Checker bundles from a debug build of the recorded commit.
2. Create the project `OfxGrip Baseline` at 1920 x 1080, 24 frames per second. Add one Resolve
   generator clip, turn it into a compound clip, because Resolve puts no filter on a generator, and
   add Gain and Spot to it. Add the Checker generator as a second clip. Add a Fusion composition as a
   third clip, with Checker, Gain, and Spot in a chain.
3. Set every parameter to a value other than its default. A script can set all of them in the Fusion
   clip. Key one Gain parameter at two frames.
4. Save. Quit Resolve and open the project again, so the values come from the saved file.
5. Write every parameter's value at the first and the last frame to
   `tests/baseline/resolve/values.txt`, with the commit, the Resolve version, and the macOS version.
6. Export a still of one frame of each clip as a 16-bit TIFF, and the project as a `.drp` file,
   into `tests/baseline/resolve/`. Git ignores the `.drp` file, because Resolve writes the network
   address of the machine and local paths into it. Keep it on the machine that recorded it.

To compare:

1. Install the same three bundles from the new build. Bump the plug-in version or delete Resolve's
   descriptor cache (Q-RESOLVE-026).
2. Import the `.drp` file. Compare every value with `values.txt`. Unfold an effect in the Inspector
   before moving the playhead: a folded effect keeps showing the values of the earlier frame.
3. Export the same stills. Each component matches the recorded one within 0.003.
4. Save, quit, open again, and compare the values once more.
