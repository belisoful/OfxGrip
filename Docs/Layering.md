# OfxGrip Layering

Date: 2026-12-23. Status: draft for the developer's review. No code follows this document yet.
`Docs/Architecture.md` describes the code as it is today.

## 1. Purpose

The developer set the roles of the libraries on 2026-12-23:

- FxGrip is highly tuned to Final Cut Pro, OfxGrip to OpenFX and its hosts, and AEGrip to After
  Effects and Premiere.
- Each library has adapter layers for the other two.
- OpenGrip is the common API. GripTruck holds the common tools.
- Each repository has an `*-Examples` repository.

OfxGrip does not have this shape today. Its public API is FxGrip's model (the manifest,
FxPlug-numbered parameter types, the extension bus), and `ofx/` lowers that model to OpenFX. This
document defines the target: a native OpenFX framework, with an FxGrip adapter and an AEGrip
adapter on top of it.

## 2. Layers

```
  adapters/fxgrip                     adapters/aegrip
  FxGrip's vocabulary on OpenFX       AEGrip's vocabulary on OpenFX
 ─────────────────────────────────────────────────────────────────────
  ofx/   the native framework, and what an OpenFX author uses
    archetypes   filter, generator, transition, retimer, transform,
                 multi-plane, kernel, inference
    blocks       mask and mix, premultiply, channels, generator extent,
                 shutter, transform parameters, license gate
    interact     overlays, custom parameter interfaces
    effect       descriptor, contexts, clips, parameters, instance, render
    ext/<host>   resolve, nuke, natron, vegas
    host         profile, quirks
    api          suites, properties, actions
 ─────────────────────────────────────────────────────────────────────
  core/ · gpu/ · inference/   host-neutral tools (GripTruck candidates)
```

Rules:

- A layer includes only the layers below it.
- `core/`, `gpu/`, and `inference/` include no OpenFX header and hold no FxGrip or After Effects
  model.
- An adapter uses only the public `ofx/` API. An adapter that needs a private path shows a gap in
  `ofx/`, and the gap is fixed there.
- The two adapters never include each other.
- An adapter never includes or links the library it is named for. FxGrip is Objective-C for macOS
  only, and AEGrip builds on Adobe headers marked confidential. OfxGrip 1.x stays self-contained.

Where a type belongs:

| Its documentation cites | Layer |
| --- | --- |
| No host API | `core/`, `gpu/`, `inference/` |
| The OpenFX specification, a host vendor's extension, or a quirk ID | `ofx/` |
| FxGrip or FxPlug | `adapters/fxgrip/` |
| AEGrip, After Effects, or Premiere | `adapters/aegrip/` |

`core/` keeps its name. The FxGrip model moves out of it, so the later GripTruck extraction still
lifts the folder whole.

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

A rejected property write is recorded, as `LoweringReport` does today.

### 3.2 `ofx/effect`

- **Identity.** An OpenFX parameter and clip is identified by its name. Native code uses the name
  or a typed handle that the descriptor returns. Numeric IDs belong to the adapters.
- **Description per context.** `ContextDescriptor` describes one context. It supplies the clips and
  parameters the specification requires. Every context also has the `Output` clip:

  | Context | Supplied |
  | --- | --- |
  | Filter | `Source` |
  | Generator | No clip. The author may declare optional ones |
  | Transition | `SourceFrom`, `SourceTo`, the `Transition` parameter |
  | Retimer | `Source`, the `SourceTime` parameter |
  | Paint | `Source`, and `Brush` with the Alpha component only |
  | General | None. The author declares the clips |

  The host controls `Transition` and `SourceTime`, so the framework offers them for reading only.
  In every context except General, a clip the author adds must be optional, and the descriptor
  rejects one that is not.

- **Clips.** Components, bit depths, and pixel aspects per clip, optional and mask clips, temporal
  access, planes and views where the host has them.
- **Parameters.** Every OpenFX type under its OpenFX name: Double, Double2D, Double3D, Integer,
  Integer2D, Integer3D, RGB, RGBA, Boolean, Choice, StrChoice, String with its modes, Bytes,
  Custom, Parametric, PushButton, Group, Page. Double types, default coordinate systems, and pages
  are the author's to set.
- **Instance.** `ImageEffect` has one hook per action: region of definition, regions of interest,
  frames needed, identity, clip preferences, time domain, output colourspace, instance edit, and
  sequence render.
- **Render.** `RenderContext` and the immutable render snapshot stay native. D-002 and D-003 apply
  to every effect.
- **State.** The hidden `ofxgrip_state` parameter and its keyed blobs stay native.

### 3.3 `ofx/ext/<host>`

This is OfxGrip's counterpart to FxGrip's FCPXML and workflow extensions. OpenFX defines no
interchange format and no companion process, so the material is per host.

| Module | In the effect API | Outside the effect API |
| --- | --- | --- |
| `resolve` | Page, source path and frame, eye, no spatial awareness, StrChoice, planar images | The nudge script, the stated timeline size, the scripting bridge (D-007) |
| `nuke` | Planes, views, transform concatenation, layout hints, camera | — |
| `natron` | Dynamic choices, custom planes, host masking and mixing, native overlay handles | — |
| `vegas` | Stereo, keyframe and progress suites, BGRA frames, render quality | — |

Each module has its own probe and its own interface. No host extension adds a virtual function to
`ImageEffect`. A capability absent from the host reads as unavailable.

### 3.4 `ofx/blocks` and `ofx/archetypes`

A block is a reusable part of an effect: its parameters, its clips, a typed reader, and optionally
an overlay and a pixel or kernel stage. An archetype is an effect base that installs blocks and
asks the author for one narrow hook.

`MaskMix` comes first. Resolve reports a mask clip as always connected (Q-RESOLVE-002), and the
block holds that rule in one place.

### 3.5 Shape for an author

The names below illustrate the target. They are not final.

```cpp
class Soften final : public ofxgrip::Filter {
	void describe(EffectDescriptor& effect) override;            // label, grouping, depths, GPU paths
	void describe(ContextDescriptor& context) override
	{
		radius_ = context.params().addDouble("radius").label("Radius").range(0, 100);
		mask_ = context.add<MaskMix>();
	}
	Error regionOfDefinition(const RegionArgs& args, RectD& region) override;
	Error render(RenderContext& context) override;
};
```

## 4. The FxGrip adapter

`adapters/fxgrip` holds the FxGrip port. An FxGrip author finds the same concepts, and
`Docs/Parity.md` stays the matrix that measures it. The 1:1 port continues here.

| Subject | Files today |
| --- | --- |
| Effect base | `Effect` with its framework extensions, derived from the native `ImageEffect` |
| Manifest | `Manifest`, `ManifestJson`, `Flags`, `Rules`, `Divider`, the lowering in `Descriptor` |
| Extension bus | `Events`, `Extension`, `ParameterExtension` |
| Services | `HostServices`, the ID-based half of `OfxHostServices` |
| Parameter model | `Parameters`, `MetaManager`, `MetaExtension`, `VisibilityExtension`, `VersioningExtension` |
| Presets | `Preset`, `Presets` |
| Menus and diagnostics | `About`, `Debug`, `I18n`, `InstanceTracker`, `Regression`, `Telemetry` |
| Analysis | `AnalysisExtension`, `ObjectTrackerAnalysis` |
| On-screen control options | `OverlayPoint` |
| Space | `SceneExtension`, `PhysicsBakeExtension`, `SpaceEffect` |
| Companion presets | `ChannelRelay` |
| Licensing menu and status parameter | `LicensingExtension` |

The adapter maps each numeric `ParameterId` to a native parameter name. Its parameter service
wraps the native one and posts the API-traffic events, so a native effect carries no bus.

## 5. The AEGrip adapter

`adapters/aegrip` gives an AEGrip author the same concepts on OpenFX. AEGrip has no code yet, so
this section fixes the scope and the landing points. The API follows AEGrip's own public headers.

| After Effects concept | Lands on |
| --- | --- |
| Command selectors | The typed actions |
| Parameters with stable disk IDs | Native parameters, with the ID in the name map |
| Popup, topic, point, 3D point | Choice, Group, Double2D, Double3D |
| Layer parameter | An optional clip |
| Arbitrary data | A Custom parameter with the interpolation callback |
| Parameter checkout at a time | A timed read in the render snapshot |
| Sequence data, flat and unflat | The keyed blobs in `ofxgrip_state` |
| Smart pre-render | Regions of interest, frames needed, and region of definition |
| Smart render | `render` with a `RenderContext` |
| Multi-frame rendering | The fully-safe thread declaration (D-003) |
| Parameter interface updates | The Secret and Enabled properties, labels, options |
| Custom interface drawing | The overlay parts over the draw suite |
| GPU device setup and render | The GPU paths and the kernel engine |

Rules:

- The adapter contains no Adobe header, type name, or constant copied from one.
- A concept without an OpenFX form is reported at describe, as an omitted parameter is today.
- Work starts when AEGrip publishes its 0.1 API.

## 6. Where today's code goes

A script read the direct includes of the 118 public headers and their same-named sources on
2026-12-23, including the uncommitted licensing files. The assignment is per file, so the splits
below move some lines from the adapter and native rows to the tools.

| Layer | Headers | Lines |
| --- | --- | --- |
| Tools (`core/`, `gpu/`, `inference/`) | 64 | about 26,800 |
| Native (`ofx/`) | 21 | about 9,600 |
| FxGrip adapter | 33 | about 14,800 |

40 includes point from a lower layer to a higher one. Six are in five tool files:

| File | Reaches up to | Change |
| --- | --- | --- |
| `KernelCatalog` | `Capabilities` in `Manifest` | Return a plain set of GPU paths |
| `KernelMetadata` | `ParameterSpec`, `ManifestJson` | Produce a neutral kernel-parameter record. The native `KernelEffect` and the adapter each lower it |
| `KernelEngine` | `ThreadingService` in `HostServices` | Move the threading, log, and path services to `core/` |
| `Scene` | `RenderSnapshot` | Move the read from a snapshot to the adapter |
| `InstanceChannel` | `Preset` | Carry opaque bytes. The adapter encodes the preset |

The other 34 are in six native files:

| File | Includes | Change |
| --- | --- | --- |
| `Effect` | 20 | Split into the native `ImageEffect` and the adapter's `Effect` |
| `Descriptor` | 7 | Split into the native descriptors and the adapter's manifest lowering |
| `OfxHostServices` | 4 | Split into native objects and the adapter's services |
| `Actions`, `Analysis`, `ChannelNudge` | 1 each | Move the shared type down or the dependent part up |

`Licensing` splits. The status, entitlement, provider interface, registry, and providers contain no
host concept and go to `core/`. The native `LicenseGate` block applies the watermark. The menu and
the mirrored parameter stay in the FxGrip adapter.

## 7. What must not change

A project saved with an OfxGrip plug-in opens after the change with the same result. These are
fixed:

- The plug-in identifiers, major versions, and deprecated majors.
- Every parameter and clip name, including the reserved `ofxgrip_*` names.
- The codecs of `ofxgrip_state`, the snapshot, and the `.fxpreset` file.
- The C contract. It describes the manifest-based effect, so it binds to the FxGrip adapter and
  keeps every function. The Rust crate follows it.

`ofxgrip::Effect` and the moved headers keep forwarding names for one minor release.

## 8. Sequence

Each step ends with the Full Check and leaves every sample working.

| # | Step | Done when |
| --- | --- | --- |
| 1 | Fix the context gaps in today's code: clips per context, the `Transition` and `SourceTime` parameters, declared clips in the generator context | The mini host renders a transition and a retimer |
| 2 | Remove the six upward includes from the tools | A build check fails on any include that points up from `core/`, `gpu/`, or `inference/` |
| 3 | Build `ofx/api` and `ofx/effect` beside the current adapter | A native test plug-in loads and renders in the mini host and in Resolve |
| 4 | Rebase the current adapter onto the native layer and move it to `adapters/fxgrip` | The descriptors of `Gain`, `Spot`, `Checker`, and `HostDump` match a dump taken before the step, saved state loads, and the include check covers every layer |
| 5 | Add `ofx/ext`, starting with Resolve | Resolve behavior is reached only through its module |
| 6 | Add the blocks and archetypes, `MaskMix` first | One sample per archetype |
| 7 | Add the AEGrip adapter | AEGrip 0.1 has a public API, and one AEGrip example runs on OpenFX |

Step 1 changes behavior and depends on no other step.

The registry records that Resolve 21.1.1 free lacks several of the native features, parametric
parameters and custom parameter interfaces among them (Q-RESOLVE-018, -019, -022). Those are tested
in the mini host, then in Natron or Nuke.

## 9. Samples

Samples move to `OfxGrip-Examples`: `Gain`, `Checker`, `Spot`, and the Rust `gain-rs`. New native
samples start there. The integration tests load `Gain`, `Checker`, and `Spot` today, so OfxGrip
keeps small test plug-ins of its own before they move. `HostDump` is a probe and stays.

## 10. Relation to the other repositories

- **OpenGrip.** An adapter gives one sibling's vocabulary on this host. OpenGrip is the common
  contract, and its `opengrip::ofx` adapter builds on the native `ofx/` API.
- **GripTruck.** It is extracted from `core/`, `gpu/`, and `inference/` once AEGrip has a second
  implementation (host libraries plan, decision 14).
- **AEGrip.** It may copy the tools. Its public API starts from After Effects and Premiere, and the
  FxGrip model reaches it through its own FxGrip adapter.
- **FxGrip.** Its adapters for OfxGrip and AEGrip are planned in its own repository.

## 11. Questions for the developer

| # | Question | Recommendation |
| --- | --- | --- |
| 1 | Is Space part of the native layer or the FxGrip adapter? | The adapter. Its math and engines are tools |
| 2 | Does a native effect get licensing without the FxGrip adapter? | Yes, through `LicenseGate` |
| 3 | Does the native layer get its own C and Rust interface? | Yes, after step 4, as an addition |
| 4 | Is Vegas in scope for 1.0? | No. Reserve the module and build Resolve, Nuke, and Natron |

## 12. Documents that change on approval

`AGENTS.md` (structure and layering rules), `Docs/Architecture.md`, `Docs/Plan.md` (sections 1, 2,
and 4), and `Docs/Parity.md` (the row that marks the versioned API wrappers as Replaced).
