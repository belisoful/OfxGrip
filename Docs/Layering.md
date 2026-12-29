# OfxGrip Layering

Date: 2026-12-24. Status: approved by the developer on 2026-12-24. Of section 9,
steps 1 to 7 are done. The Resolve project of step 1 opens unchanged after step 5c (`Docs/Testing.md`).
`Docs/Architecture.md` describes the code as it is today.

## 1. Purpose

The developer set the roles of the libraries on 2026-12-23:

- FxGrip is highly tuned to Final Cut Pro, OfxGrip to OpenFX and its hosts, and AEGrip to After
  Effects and Premiere.
- Each library has adapter layers for the other two.
- OpenGrip is the common API. GripTruck holds the common tools.
- Each repository has an `*-Examples` repository.

Before step 4 the public API was FxGrip's model (the manifest, FxPlug-numbered parameter types, the
extension bus), and `ofx/` lowered that model to OpenFX. This document defines the target: a native
OpenFX framework, with an FxGrip adapter and an AEGrip adapter on top of it.

## 2. Layers

```
  adapters/fxgrip                     adapters/aegrip
  FxGrip's vocabulary on OpenFX       AEGrip's vocabulary on OpenFX
 ─────────────────────────────────────────────────────────────────────
  ofx/   the native framework, and what an OpenFX author uses
    archetypes   filter, generator, transition, retimer, transform,
                 multi-plane, kernel, inference, space
    features     licensing, scene, physics bake, analysis, versioning,
                 visibility, localization, About, Debug
    ext/<host>   resolve, nuke, natron
    effect       descriptor, contexts, clips, parameters, instance, render
     components  the mechanism features and blocks are built on
     interact    overlays, custom parameter interfaces
    host         profile, quirks
    api          suites, properties, actions
 ─────────────────────────────────────────────────────────────────────
  tools   core/ · gpu/ · inference/ · mac/      stores   licensing/
          host-neutral (GripTruck candidates)            fxfactory, storekit
```

Rules:

- A layer includes only the layers below it. `effect`, `components`, and `interact` are one layer in
  three folders, because an effect owns its components and its overlay.
- The tools include no OpenFX header and hold no FxGrip or After Effects model.
- A store provider includes only the tools. One registration unit, linked by default, includes the
  store providers and registers them (D-010).
- An adapter uses only the public `ofx/` API. An adapter that needs a private path shows a gap in
  `ofx/`, and the gap is fixed there.
- The two adapters never include each other.

Where a type belongs:

| The type | Layer |
| --- | --- |
| Works without any host | Tools |
| Is defined by the OpenFX specification, a host vendor's extension, or a quirk ID | `ofx/` |
| Is a feature an OpenFX author wants, whichever library had it first | `ofx/features` |
| Exists to match FxGrip's way of declaring or observing an effect | `adapters/fxgrip` |
| Exists to match AEGrip's way of declaring or observing an effect | `adapters/aegrip` |

## 3. The native layer

### 3.1 `ofx/api`

This is the counterpart of FxGrip's versioned API wrappers. OpenFX versions along four axes, and
each has a typed form:

| Axis | Form |
| --- | --- |
| Suites, by name and version | One wrapper per suite and version, with a raw accessor beside the checked one |
| Properties, by string on one kind of object | Typed keys grouped by the object that owns them |
| Actions, by string | The closed `Action` enum with typed arguments and typed replies |
| Reserved parameter names | Named constants with the rule each one carries |

A rejected property write is recorded in the `DescribeReport`.

### 3.2 `ofx/effect`

**Identity.** The host knows an OpenFX parameter by its name, and native code uses the name or a
typed handle. The handle carries a `ParameterId`, because the render snapshot, the overlays, and
the kernel tools are keyed by one.

- The author declares an ID → the framework uses it.
- The author declares none → the framework assigns one per name when the plug-in is described. The
  same name has the same ID in every context and instance.
- Assigned IDs start at 0x80000000. A native effect that declares an ID in that range is rejected,
  so an ID declared in a later context cannot collide with one already assigned.
- The native descriptor rejects a duplicate ID, and an ID from 9991 to 9999. The framework holds
  that range for its own parameters. Only 9991 (channel) and 9995 (meta) belong to the FxGrip
  adapter.
- An assigned ID is never written to a project or a file. Native persisted data is keyed by name.
- The adapters require declared IDs for every parameter, so nothing is assigned and an existing
  plug-in keeps any ID it has. FxGrip's saved data keeps using them.

D-002 stays as written for declared IDs. A snapshot that uses assigned IDs is valid only in the
process that built it.

**Description per context.** `ContextDescriptor` describes one context. It supplies the clips and
parameters the specification requires. Every context also has the `Output` clip:

| Context | Supplied |
| --- | --- |
| Filter | `Source` |
| Generator | No input clip |
| Transition | `SourceFrom`, `SourceTo`, the `Transition` parameter |
| Retimer | `Source`, the `SourceTime` parameter |
| Paint | `Source`, and `Brush` with the Alpha component only |
| General | None. The author declares the clips |

- The host controls `Transition` and `SourceTime`, so the framework offers them for reading only.
- In every context except General, a clip the author adds must be optional. The descriptor rejects
  one that is not.

**Clips.** Components, bit depths, and pixel aspects per clip, optional and mask clips, temporal
access, field order, and planes and views where the host has them.

**Parameters.** Every OpenFX type under its OpenFX name: Double, Double2D, Double3D, Integer,
Integer2D, Integer3D, RGB, RGBA, Boolean, Choice, StrChoice, String with its modes, Bytes, Custom,
Parametric, PushButton, Group, Page. Double types, default coordinate systems, and pages are the
author's to set.

**Parameter observers.** `ParamSet` accepts observers, and an effect with none pays nothing:

- Before a write of a value, label, flag, option, or range, an observer may change what is written,
  reject the write, or answer in place of the host.
- After a write, an observer sees the result.
- After a read of a value, label, or flag, an observer may replace the result.

The FxGrip adapter posts its API-traffic events from an observer, so a read or write by a native
feature is still seen on the bus.

**Instance.** `ImageEffect` has one hook per action:

- Lifetime: create, destroy, sync private data, purge caches, instance edit.
- Change: begin, changed with its reason, end.
- Geometry and time: region of definition, regions of interest, frames needed, time domain,
  identity.
- Format: clip preferences, output colourspace.
- Render: sequence begin, render, sequence end.
- Graphics context: OpenGL attached and detached.
- Resolve's dialog action reaches the effect through the `resolve` module.

**Render.** `RenderFrame` and the immutable snapshot are native, with render scale, tiles, and field
handled there. `RenderContext` is the adapter's type over a `RenderFrame`. D-002 and D-003 apply to every effect. The dispatcher applies the license
watermark after `render()`.

**State.** The hidden `ofxgrip_state` parameter and its keyed blobs stay native.

### 3.3 `ofx/components`

A component is a part of an effect with its own lifecycle. It replaces the extension bus as the
way the native layer is built.

- It declares parameters and clips when a context is described.
- It has hooks for create, destroy, changed, sync, and snapshot building.
- It reads and writes its own blob in `ofxgrip_state`.
- It may supply an overlay and a pixel or kernel stage.
- Each hook runs in a stated order, by priority. The framework's features keep today's priorities.
- The author's hook has one defined place per action. On create and on change it runs after the
  components. For the geometry actions and render it runs first, and components may replace its
  answer.

Features and blocks are both components. A feature is installed by the framework or by a setting. A
block is installed by the author, and has a typed reader. `MaskMix` comes first: Resolve reports a
mask clip as always connected (Q-RESOLVE-002), and the block holds that rule in one place. The
others are premultiply, channels, generator extent, shutter, and transform parameters.

### 3.4 `ofx/features`

| Feature | What is native |
| --- | --- |
| Licensing | The `ofxgrip_licensed` and `ofxgrip_licensing` parameters, the menu, the license state in the snapshot, the debug override, and the watermark. The dispatcher applies the watermark, and a frame type with no watermark path fails the render (D-010). An author cannot leave it out |
| Scene | The camera and light parameters and their capture into the snapshot. On Nuke, the camera extension is a second source |
| Physics bake | The bake pass and its stored frames |
| Analysis | The analysis pass, and object tracking over it |
| Versioning | The stored version record and the migration hook |
| Visibility | The rules that hide and disable parameters |
| Localization | The string tables, applied at describe and through a parameter observer that localizes writes and restores keys on reads |
| About, Debug, instance tracking | The menus and the live-instance list |

Space is not specific to Final Cut Pro. Its parts go where their dependencies put them:

| Part | Layer |
| --- | --- |
| Math, motion, particles, fast multipole method, interaction field, simulation store | Tools, `core/` |
| Scene model, engine interface, CPU engine | Tools, `core/` |
| Slang scene renderer (`KernelScene`) | Tools, `gpu/` |
| SceneKit engine | Tools, the Mac module, behind the engine interface |
| `SceneCapture`, `PhysicsBake` | `ofx/features` |
| `SpaceStage`, `SpaceImageEffect` | `ofx/archetypes` |

### 3.5 `ofx/ext/<host>`

This is OfxGrip's counterpart to FxGrip's FCPXML and workflow extensions. OpenFX defines no
interchange format and no companion process, so the material is per host.

| Module | In the effect API | Outside the effect API |
| --- | --- | --- |
| `resolve` | Page, source path and frame, eye, no spatial awareness, planar images, the dialog action | The nudge script, the stated timeline size, the scripting bridge (D-007) |
| `nuke` | Planes, views, transform concatenation, layout hints, camera | — |
| `natron` | Dynamic choices, custom planes, host masking and mixing, native overlay handles | — |

- Each module has its own probe and its own interface, and adds no virtual function to
  `ImageEffect`. A capability absent from the host reads as unavailable.
- The vendored OpenFX headers hold no vendor constants. Each module declares the ones it uses, as
  `ResolveExtensions` does today (D-001). The constants are in `api`, because an action reads them.
- A host whose differences are quirks only, such as Fusion or Catalyst, has a profile and no module.
- Vegas Pro gets a profile and no module in 1.0.

### 3.6 Shape for an author

An archetype is a base class for one kind of effect. It declares the contexts and the standard clips,
and its author writes `configure`, `declare`, and the render. An effect of another kind derives from
`ImageEffect`:

```cpp
class Soften final : public ofxgrip::ImageEffect {
	void describe(EffectDescriptor& effect) override;            // label, grouping, depths, GPU paths
	void describeInContext(ContextDescriptor& context) override
	{
		radius_ = context.params().addDouble("radius").label("Radius").range(0, 100);
		mask_ = &context.add<MaskMix>();
	}
	std::optional<RectD> regionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot) override;
	Error render(RenderFrame& frame) override;

	DoubleParam radius_;
	MaskMix* mask_{nullptr};
};
```

## 4. What an adapter is

An adapter is a set of C++ headers in this repository that lets an author who knows a sibling
library write an OpenFX effect with that library's concepts and names. Its types live in
`ofxgrip::fxgrip` or `ofxgrip::aegrip`.

- It is implemented on the public `ofx/` API.
- It never includes or links the sibling library. FxGrip is Objective-C for macOS only, and AEGrip
  builds on Adobe headers marked confidential. OfxGrip 1.x stays self-contained.
- It promises the same concepts and the same saved formats. It does not promise that a sibling's
  source file compiles unchanged.
- One effect source for every host is OpenGrip's job.

## 5. The FxGrip adapter

`adapters/fxgrip` holds what is FxGrip's own way of declaring and observing an effect:

| Subject | Files today |
| --- | --- |
| Effect base | `Effect`, derived from the native `ImageEffect` |
| Manifest | `Manifest`, `ManifestJson`, `Flags`, `Divider`, `Regression`, and the lowering in `Descriptor` |
| Event bus | `Events`, `Extension`, `ParameterExtension`, `Telemetry` |
| ID-based services | `HostServices` and `Parameters`, the ID-based half of `OfxHostServices` |
| Tags and meta | `MetaManager`, `MetaExtension` |
| Presets | `Preset`, `Presets`, `ChannelRelay` |
| Point control options | `OverlayPoint` |

- **Bus.** The adapter registers a native component at each priority its extensions use, and one
  parameter observer. They post FxGrip's events in today's order, with the adapter's extensions
  interleaved with the native features. An existing `Extension` runs unchanged.
- **Manifest and contexts.** An effect has one manifest. The adapter answers
  `describe(ContextDescriptor&)` by lowering that manifest in each context, as today. The native
  descriptor adds what the context requires.
- **Features.** A manifest key such as `scene`, `physicsBake`, or `licensing.provider` installs the
  native feature. The feature keeps its reserved ID.

The port of FxGrip stays 1:1, and `Docs/Parity.md` stays the matrix that measures it. A ported
feature goes into the tools or `ofx/features`, and its manifest key and events go into the adapter.

## 6. The AEGrip adapter

`adapters/aegrip` follows AEGrip's native API at commit `d25b0c2`, which `Namespace.hpp` names. AEGrip had
no 0.1 release at that commit, so its API can still change. `Docs/Architecture.md` describes the adapter's
code.

| Concept | Host | Landing point |
| --- | --- | --- |
| Command selectors | AE, Premiere software path | None. The author writes one `const Effect` per process, and `EffectAdapter`, a native `ImageEffect`, runs it for each instance |
| Parameters with disk IDs | Both | Native parameters named `p<ID>` |
| Popup | Both | A choice without the separators |
| Point | Both | Double2D. The effect gets the pixels of the render, with y down |
| 3D point | AE | Double3D in percentages of the layer |
| Layer parameter | AE | An optional clip named `p<ID>`. Resolve's Edit and Color pages cannot connect one |
| Arbitrary data | AE | Custom holding the flattened bytes as base64 text, with the interpolation callback |
| Text | AE | OpenFX's string parameter, which the host's own field edits |
| Keyframe writes | AE | The parameter suite, in one undo step |
| Color dialog | AE | The system's dialog, `core/ColorPicker.hpp` |
| Sequence data | Both | The blob `aegrip.instance` in `ofxgrip_state`. `aegrip.params` lists the parameters the saved project knew. Render never writes one |
| Smart pre-render and render | AE | One hook, `preRender`. It runs for the region of definition, the regions of interest, the frames needed, and each render |
| Parameter checkout at another time | AE | A read in `preRender`. The descriptor states `readsOtherTimes` |
| Drawing in the composition window | AE | The overlay parts |
| Drawing in the effect controls | AE | A panel over the image, which the checkbox `p<ID>control` opens. Resolve has no custom parameter interfaces (Q-RESOLVE-019) |
| GPU filter entry | Premiere | `FrameKernel`, on the kernel engine, and `FrameStage`, on the pixel and the resampling stage |
| Mask path | AE | A path the user draws over the image, which the checkbox `p<ID>control` opens. The host keeps it as text, and it animates |
| Features | Both | `adapters/aegrip/features`. A feature is a thin layer over the component of `ofx/features` or the tool that does the work |
| Analysis | Both | A pass in the user's click. The records are in the arbitrary value `kInstanceState` |
| Physics bake, generated clips | Both | OfxGrip's components, with their own keys in `ofxgrip_state` |

These have no counterpart: custom commands, external dependencies, messages between plug-ins, comparing
and printing arbitrary data, a key of a cached frame, the composition's camera, lights, and background, the
description of a clip, cursors, and audio. Of the flags that change with the parameters, OpenFX has the one
for a picture that changes with time.

Rules:

- A source of AEGrip compiles after changes to its includes, its namespace, and its entry macro. A function
  without a counterpart exists, does nothing or answers `Unsupported`, and says so in its comment.
- `CoreNames.hpp` lists each public name of a `core` or `gpu` header that AEGrip has too. A new tool joins the
  list. A store provider stays out, because it is optional in a build.
- The adapter contains no Adobe header, and no type name or constant copied from one.
- The same `RenderInfo` gives the same answer in every run of `preRender`, because OpenFX asks for the
  three parts in separate actions.
- A control that the effect draws writes a parameter or the instance's data only in a click, a drag, or a key
  event, as After Effects requires. The adapter refuses any other write.
- The effect reads and writes straight color. Channel order, pixel ranges, and 16-bit white are OpenFX's.
- A feature reuses a component of the native layer or a tool. It holds code of its own only where AEGrip's
  contract differs, as with records that follow undo.
- Render threads write no instance state. A component whose data a render changed asks the host for a sync.
- The parts that AEGrip's native API lacks at that commit stay out: transitions, generators, and transforms.

## 7. Where today's code goes

The table sorts the 118 public C++ headers and their same-named sources at commit `69694d1`.

| Layer | Headers | Lines |
| --- | --- | --- |
| Tools | 65 | about 27,900 |
| Stores | 3 | about 1,500 |
| Native, `ofx/` without features | 22 | about 9,900 |
| Native, features | 11 | about 3,400 |
| FxGrip adapter | 17 | about 8,600 |

67 direct includes point from a lower layer to a higher one: 9 in the tools, 2 in the stores, 34 in
the native layer, and 22 in the features. The count is a lower bound. A file that reaches the
manifest through `Effect.hpp` does not appear in it. The table leaves out about 4,700 lines with no
same-named public header, mainly the C contract, the Mac module, and the fast multipole sources.

### 7.1 Tools

| File | Reaches up to | Change |
| --- | --- | --- |
| `HostServices` (the source of several) | — | Split `ThreadingService`, `LogService`, and `PathService` into a tools header |
| `KernelEngine` | `HostServices` | Include the new header |
| `KernelCatalog` | `Capabilities` in `Manifest` | Return a plain set of GPU paths |
| `KernelMetadata` | `ParameterSpec`, `ManifestJson` | Produces a neutral kernel-parameter record. The native kernel archetype and the adapter each lower it. The D-009 contract does not change |
| `Scene` | `RenderSnapshot` | Move the read from a snapshot to the scene feature |
| `InstanceChannel` | `Preset` | Carry opaque bytes. The adapter encodes the preset |
| `Licensing` | `Manifest`, `Extension` | Split the status, entitlement, provider interface, and registry into a tools header |
| `LicensingProviders` | The two store providers | Move their registration to the store registration unit. Naming a provider in `licensing.provider` keeps working, from C and Rust too |
| `FxFactoryRuntime`, `StoreKitSignature`, `StoreKitLauncher` in the Mac module | The store headers | Move them to the stores |

Step 3 made these changes. They differ from the table in three places:

- `ParameterType` moved to a tools header, `ParameterType.hpp`. A kernel's metadata names its
  parameter types with the same words as a manifest, so the vocabulary is part of the D-009 contract.
- A kernel-parameter record holds the fields a kernel needs and the record's JSON.
  `KernelManifest` lowers it to a `ParameterSpec`.
- A channel message carries a property-list value, because the message file stores the preset as a
  nested dictionary and its format does not change.

The new tools headers are `Services.hpp`, `LicensingSeam.hpp`, `ParameterType.hpp`, and `Uuid.hpp`.
`StoreProviders` is the registration unit. `cmake/OfxGripLayers.cmake` lists the files of the two
layers, and `cmake/OfxGripCheckLayers.cmake` is the include check, which every build runs.

### 7.2 Native

| File | Change |
| --- | --- |
| `Plugin` | The dispatcher is the largest hidden dependency: about 50 lines name the manifest and about 40 name the bus, an event, or an extension. It calls native hooks and components after the split |
| `Effect` | Split into the native `ImageEffect` and the adapter's `Effect` |
| `Descriptor` | Split into the native descriptors and the adapter's manifest lowering |
| `OfxHostServices` | Split into native objects and the adapter's services |
| `KernelEffect` | Take its parameters from the kernel-parameter record, and run its kernels through `KernelProgram` |
| `InferenceEffect`, `InferenceGenerator`, `InferenceVideoEffect` | Stand on `InferencePass` and `InferenceClip` |
| `Interact` | Keep the ID-keyed overlay values. Take the IDs from native handles |
| `RenderWatermark` | Include the render context without `Effect` |
| `SpaceEffect` | Stand on `SpaceStage` |
| `Actions`, `Analysis`, `ChannelNudge` | Move one shared type down or the dependent part up |

### 7.3 Features

Each of the 11 features is an `Extension` or depends on one today, except object tracking, which
depends on the services. Each becomes a component. This is the second largest piece of work after
`Effect` and `Plugin`.

## 8. What must not change

A project saved with an OfxGrip plug-in opens after the change with the same result. These are
fixed:

- The plug-in identifiers, major versions, and deprecated majors.
- Every parameter and clip name, including the reserved `ofxgrip_*` names.
- The format of `ofxgrip_state` and of each blob in it. The tags and meta blob holds numeric IDs.
- The `.fxpreset` format, which holds numeric IDs.
- The text formats of custom parameter values, such as curves, gradients, and paths.
- The C contract. It describes the manifest-based effect, so it binds to the FxGrip adapter and
  keeps every function. The Rust crate follows it.

The snapshot codec is not in this list. Nothing outside the tests encodes a snapshot today.

`ofxgrip::Effect` and the moved names stay available for one minor release. A forwarding header
stays at each old path, because the adapter and feature headers live under `ofxgrip/core/` today. A
plug-in that forward-declares a moved class must include the header instead.

## 9. Sequence

Each step ends with the Full Check and leaves every sample working.

| # | Step | Done when |
| --- | --- | --- |
| 1 | Record a baseline with a set of test plug-ins that covers every parameter type, every feature, and the kernel, inference, and Space bases. Under every mini-host profile, record the descriptor properties, the event order of a scripted session, and the pixels of rendered frames. Record saved state strings and presets, and one Resolve project with its parameter values and a rendered frame | Tests compare the mini-host records. The Resolve comparison is a written manual check |
| 2 | Fix the context gaps in today's code: clips per context, the `Transition` and `SourceTime` parameters, declared clips in the generator context. Add the retimer and paint contexts to the mini host | The mini host renders a transition, a retimer, and a paint effect. The baseline changes only where this step says so |
| 3 | Split the tools and the stores (section 7.1) | A build check fails on any include that points up from the tools or the stores, Mac sources included |
| 4 | Build `ofx/api`, `ofx/effect`, `ofx/components`, the Resolve module, and a native entry point and dispatcher beside the current code | A native test plug-in loads and renders in the mini host and in Resolve |
| 5a | Move today's dispatcher onto components, with the event bus as a component | The baseline matches |
| 5b | Move the features, one per change | The baseline matches after each |
| 5c | Rebase `Effect` as the FxGrip adapter, move the headers, and remove the old dispatcher | The baseline matches, the Resolve project loads, and the include check covers every layer |
| 6 | Add the blocks and archetypes, `MaskMix` first, then the Nuke and Natron modules | One sample per archetype |
| 7 | Add the AEGrip adapter | One AEGrip example runs on OpenFX |

Step 4 built the layer as section 3 describes. The code settled these points:

- A class that derives from `ImageEffect` declares its parameters in `describeInContext` and keeps the
  returned handles as members. The framework runs the same function on each new instance to fill
  them, and an instance whose declaration differs from the description fails to create.
- An effect describes itself on short-lived objects of its own class. `EffectDescriptor` is a plain
  structure.
- A hook that keeps the host's default returns an empty optional. An error in such a hook is thrown
  as an `OfxGripException`.
- `render` takes a `RenderFrame`. An OpenGL render gets a frame without images.
- A parameter that the host lacks (`StrChoice`, `Bytes`, `Parametric`) is left out and reads as its
  default. A curve reaches the snapshot as samples.
- `ParamObserver` covers the reads and writes of values, and the changes of a label, a flag, the
  entries of a choice, and a range.
- `requestDialog` is in `ofx/effect`, because the dialog suite is
  part of OpenFX. No live host has run it.

Step 5a gave both dispatchers one implementation of the instance actions, `InstanceActions`:

- An `Effect` got a native side, `ManifestEffect`, on the same `HostInstance`. It answered the native
  hooks with the hooks of the `Effect`. Step 5c folded it into `Effect`.
- `EventBusComponent` is its one component. It posts the instance events. The features still
  subscribe to the bus, so one component keeps their order. Step 5b adds components as it moves
  features.
- The `Effect` posts `FinishSetup`, `AddedToDocument`, and `ParameterClicked`, which fall between
  the hooks of an `Effect`. It draws the license watermark before the `Render` event.
- `OfxHostServices` still posted the `Api…` events until step 5c.
- `Component` gained `changesBegan`, `changesEnded`, `flush`, `sequenceBegan`, and `sequenceEnded`. A
  component adds to a snapshot after the effect.

Step 5b moves one feature per change. A feature that moved is a component in `ofx/features`, and
these points hold for each:

- The FxGrip side of the feature is a function in `ManifestFeatures.cpp` that makes it from the manifest.
- The feature reads and writes parameters by name through `ParamAccess`, a private interface. A native
  effect answers it from its `ParamSet`, and a manifest-based one from `ParameterService`, so the
  `Api…` events still fire. Step 5c removed the second answer.
- The old header under `core/` forwards to the new one, with the old class name as an alias. The
  class is no longer an `Extension`, so `ExtensionSystem` does not list it and code that loaded one
  itself does not compile.
- Every feature keeps its place among the observers of the bus. `Effect::makeFeatures` gives each one a
  priority per event, and `EventBusComponent` runs it between the observers, which get the event in
  priority ranges (`PriorityRange`). At its own priority the feature runs first.
- A native effect gets a feature's parameters where it adds the feature, under the same reserved
  `ofxgrip_*` names (`FrameworkParams`). `ParamSetDescriptor` still refuses those names from an
  author.
- The manifest records of those parameters are in `src/adapters/fxgrip/ManifestParameters.cpp`.
- An observer's veto stops the observers after it. It no longer stops a feature that moved.
- The baseline records lose the line that lists the feature as an extension. No other line changes.

| Feature | Moved | Notes |
| --- | --- | --- |
| Versioning | Yes | `Versioning`. On a native effect a rename copies the keyframes too. Since step 5c a manifest-based effect does the same |
| Visibility | Yes | `Visibility`, with rules by parameter name. A native effect names a choice's option by its label |
| About menu | Yes | `About`. The menu is a choice, `ofxgrip_about` |
| Debug menu | Yes | `Debug`. The menu is a choice, `ofxgrip_debug`. The feature takes the names that stay hidden, which are the `NoDebug` parameters of a manifest |
| Instance tracking | Yes | `InstanceTracker`. The registry holds `ImageEffect` pointers, and `Effect::from` gives the `Effect` of one. A native effect is grouped by its plug-in identifier |
| Localization | Yes | `Localization`. The host gets the display strings, and an instance keeps the keys (`Component::described`). On a manifest-based effect the `Api…` events carry the parameter traffic, so an extension named `I18n` localizes them. The string table is a tool, `core/StringTable` |
| Analysis | Yes | `Analysis`, the records and the pass. The pass calls an `AnalysisPass` per frame. On a manifest-based effect that is the object trackers and `Effect::onAnalyzeFrame`. A native effect runs a `TrackerPass`, because the tracker parameter is a type of the manifest |
| Physics bake | Yes | `PhysicsBake`. The bake is saved as before |
| Scene | Yes | `SceneCapture`, which declares the camera and the lights on a native effect. `addSceneParameters` declares them in a manifest. `Effect::buildSnapshot` runs the components, so its snapshot has the scene |
| Licensing | Yes | `Licensing`, for a `LicensedProduct`. The instances with one declaration share a provider. The framework draws the watermark. On a manifest-based effect the mark stays before the `Render` event |
| Instance channel | No | The native `Channel` and the `ChannelRelayExtension` both use `ChannelMailbox`. The relay reads presets, which are a type of the adapter, and the native feature hands any payload to the effect |
| Menus of actions | New | `ActionMenu`. The FxGrip adapter has the presets control, and the AEGrip adapter has `MenuFeature` |
| The others in section 3.4 | No | |

Step 5c made `Effect` a class derived from `ImageEffect` and removed the second dispatcher:

- `EventBusComponent` is still the one component of an `Effect`. It makes the host services and the
  features when the instance is created, so section 5's component per priority was not needed.
- `ManifestPlugin` holds one registered version of a manifest. Its lowering writes native declarations,
  and the native layer writes them to the host. A test that called the old lowering directly has no
  replacement.
- The parameters of an `Effect` are in its `ParamSet`. One observer posts the `Api…` events and keeps a
  font menu's value a family name. The `I18n` extension stays on the bus, where it keeps its place
  among the observers.
- The native layer gained what the adapter lacked: a class that only describes
  (`EffectRegistration::describer`), versions that differ (`registerEffectVersions`), a creation status
  that keeps the instance (`ImageEffect::creationStatus`), a snapshot from given render information
  (`snapshotFor`), and a default position that is not stated to the host
  (`CoordinateSystem::HostDefault`).
- A new instance no longer counts as a saved one when the framework stored state before the
  versioning feature ran. A native effect on Resolve had that error.
- A rename between two types converts the current value on every effect. A value that does not convert
  fails the migration of a native effect, and becomes zero on a manifest-based one, as before.
- The baseline records gained properties with their default values: the single-instance flag, the
  label, optional, mask, and temporal properties of the output clip, and the script name of a font
  menu's hidden family string, which is now also listed on the page. A write by the framework inside a
  change no longer posts a second `BeginInstanceChanged` and `EndInstanceChanged`. No other line
  changes.
- The adapter's types are in `ofxgrip::fxgrip`. `Divider` and `OverlayPoint` stay in the tools, where
  step 3 put them, and `Rules` joined them, because the native visibility feature reads the same
  expressions.
- `KernelEffect`, the inference effects, and `SpaceEffect` are in the adapter and derive from `Effect`.

Step 6 added the blocks, the archetypes, and the Nuke and Natron modules:

- An author who gives an effect its parameters in a manifest needs `Effect` as the base. So an adapter
  effect does not derive from the native archetype. Both hold the same object, which does the work:
  `KernelPrograms` and `runKernel`, `InferencePass`, `InferenceClip`, or `SpaceStage`.
- The names `KernelEffect`, `InferenceEffect`, and `SpaceEffect` reach the namespace `ofxgrip` through
  the forwarding headers. The native classes are `KernelImageEffect`, `KernelImageGenerator`,
  `KernelTransitionEffect`, `InferenceImageEffect`,
  `InferenceImageGenerator`, `InferenceSequenceEffect`, and `SpaceImageEffect`.
- `FilterEffect`, `GeneratorEffect`, and `TransitionEffect` have the hooks `prepare`, `prepareContext`,
  and `conclude` for a base class between them and an effect. An effect overrides `configure` and `declare`.
- A component filters an input before the effect reads it (`rendering`) and changes the output after it
  (`rendered`). `Unpremultiply` and `MaskMix` use the two. A component that has no code for a GPU
  removes that GPU from the descriptor (`rendersOn`).
- The blocks and the archetypes draw with two embedded kernels, `GripPixelStage` and `GripResample`, on
  the CPU, Metal, and CUDA. OpenCL runs a source of the same stages.
- A block states whether it changes the image (`changesRender`). `TransformEffect` gives Nuke its
  matrix only where no block does.
- The host modules fill `ExtensionProperty` lists on the effect, clip, and parameter descriptors, so
  `ImageEffect` has no virtual function for a host.
- `ChannelSelect` declares no switches where Natron adds its own (Q-NATRON-009). `MaskMix` keeps its
  parameters there.
- A clip has a layout of two channels, `Components::XY`, for motion and disparity. The C interface and
  the Rust crate have it too.
- The Nuke and Natron modules run in the mini host only. No live Nuke or Natron has run them.
- A run of `InferenceVideoEffect` that failed at once posted `Failed` twice. It posts it once.
- The baseline records gained the two requests for Nuke's plane suites. No other line changes.

Step 7 added the AEGrip adapter:

- The plan was to wait for AEGrip 0.1. The developer started the step on 2026-12-27, before that release.
- AEGrip's Soften sample is the example. It renders in the mini host on the CPU and Metal, and under the
  Resolve, Nuke, and Natron profiles. Its kernel matches the CPU on an NVIDIA card within the
  test's tolerance. That test calls the CUDA backend directly. No live host has run the sample.
- The adapter uses the public native API and added nothing to it. The events of `OverlayControl`, a tool,
  became virtual, so a control without parts takes every event itself. `FlatType`, the flat form of
  arbitrary data, joined the tools.
- The baseline records do not change.

Step 2 changed today's code as the context table in section 3 describes, with one difference. Today's
manifest declares one clip list for every context, so a clip marked as required is made optional
outside the General context, and the describe report warns about it. The native `ContextDescriptor`
rejects it.

The parity work edits the same files:

- Steps 1 and 4 can run beside it.
- Step 2 edits `Descriptor` and `Plugin`. Step 3 edits the licensing files. Each starts when no
  session has uncommitted work in those files.
- Steps 5a and 5c each land as one coordinated change while the parity work is paused. Step 5b
  pauses only work on the feature that moves.
- Until step 5b, new parity code follows the table in section 2: the feature in one file, its
  manifest key and events in another.

The registry records that Resolve 21.1.1 free lacks parametric parameters and custom parameter
interfaces (Q-RESOLVE-022, -019). Those are tested in the mini host, then in Natron or Nuke.

## 10. Samples

`OfxGrip-Examples` holds one native sample per archetype. It is a project of its own that adds OfxGrip
with `add_subdirectory`. `Gain`, `Checker`, `Spot`, `Soften`, and the Rust `gain-rs` stay in this
repository, because the integration tests load them (decided 2026-12-29). `HostDump` is a probe and
stays too.

## 11. Relation to the other repositories

- **OpenGrip.** Its `opengrip::ofx` adapter builds on the native `ofx/` API. Its C contract is a
  reason to add a native C interface to OfxGrip later.
- **GripTruck.** It is extracted from the tools once AEGrip has a second implementation (host
  libraries plan, decision 14).
- **AEGrip.** It may copy the tools after step 3. Its public API starts from After Effects and
  Premiere, and the FxGrip model reaches it through its own FxGrip adapter.
- **FxGrip.** Its adapters for OfxGrip and AEGrip are vocabulary on FxPlug, in its own repository.

## 12. Decisions

Decided by the developer on 2026-12-24:

- Space is not specific to Final Cut Pro, so it is not in the FxGrip adapter.
- Licensing is native.
- Native C and Rust interfaces come later.
- An adapter promises a sibling's concepts and saved formats. It does not promise that a sibling's
  source compiles unchanged.
- FxGrip still runs only on FxPlug (decision 3 of the host libraries plan). Its adapters add
  vocabulary.
- AEGrip resumes after step 3, so it copies clean tools.
- Presets and tags stay in the FxGrip adapter as an exception to the feature rule. They depend on
  FxFactory's format and numeric IDs.
- Vegas Pro is not in scope for 1.0.
- Natron is the live host for what Resolve lacks. Step 6 needs it.

Decided by the developer on 2026-12-29:

- The samples stay in `plugins/` and `rust/`. They do not move to `OfxGrip-Examples` (section 10).
- Four parts of FxGrip are left out: the views of web pages and videos on Windows, the fragment
  shader path, a telemetry sink, and an effect's own controls inside the host's panel.

## 13. Documents that change with the code

Each changes in the step that changes what it describes:
`AGENTS.md` (structure and layering rules), `Docs/Architecture.md`, `Docs/Plan.md` (sections 1, 2,
and 4), and `Docs/Parity.md` (the row that marks the versioned API wrappers as Replaced).
