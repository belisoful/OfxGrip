# Space plan

This plan ports FxGrip's Space subsystem (3D scenes, particles, and physics) to OfxGrip. It answers
the questions in `Parity.md` section 6 and orders the work. Items marked **Decision** need the
developer.

## 1. What FxGrip has

| Part | FxGrip files | Lines | Depends on |
| --- | --- | --- | --- |
| Fast multipole method (tree, expansions, near-field kernel, batch field, Biot-Savart) | `FxGripFMM*` | 2,250 | C, libdispatch, `simd` |
| Particle variation (stateless integer hash) | `FxGripParticleRand` | 109 | C, `simd` |
| Camera motion (velocity at t from t−dt and t+dt, focus distance) | `FxGripSpaceMotion` | 207 | C, `simd` |
| Inter-particle force settings | `FxGripParticleInteraction` | 215 | Foundation |
| Simulation store and bake | `FxGripPhysicsSimulationStore`, `FxGripPhysicsBake` | 450 | Foundation, FxPlug |
| Engine-neutral effect (scene capture, render seam) | `FxGripSpaceEffect`, `NSCoder+FxPlug` | 530 + 456 | FxPlug 3D and lighting APIs, Metal |
| SceneKit engine | `Space/SceneKit/` | 2,923 | SceneKit, Metal |
| RealityKit engine | `FxGripRealityKit/` | 3,001 | RealityKit (Swift), Metal |
| Tests | `FxGripTests/Space/`, `FxGripRealityKitTests/` | 8,383 | XCTest, about 330 tests |

Two facts shape the port:

- The physics core is plain C over `simd`. Only the engines and the scene capture touch Apple
  frameworks.
- FxGrip defines no scene parameters. The host supplies the camera and lights, and a plug-in
  adds content in `updateSceneContents` or through an authored scene template.

## 2. Scene source

FxPlug supplies the camera (`Fx3DAPI_v5`: layer, view, and projection matrices, focal length,
frustum) and the lights (`FxLightingAPI_v3`). OpenFX has no camera or light API, and Resolve gives
an OpenFX plug-in no access to the Fusion page's 3D scene.

- The scene source is a parameter set that a Space effect declares through one manifest call:
  camera position, target, roll, focal length on a 24 mm sensor height, near and far, and up to
  eight lights (kind, color, intensity, position, a target the light points at, spot angles). Each animates, so the
  motion samples at t−dt and t+dt come from the same parameters.
- A host route replaces the parameters where one exists. Nuke's camera extension
  (`NukeOfxCameraSuite` in the OpenFX extensions) is the candidate. HostDump logs whether the host
  vends the suite. Natron 2.5 does not. A probe in Nuke decides it.
- Without either, the scene has the default camera, which frames the layer plane, and no lights.
  FxGrip's default camera is the identity.

## 3. Snapshot

`SceneCapture` stores a `SceneSnapshot` among the render snapshot's extras under
`ofxgrip.scene`, read before render like every other value. `sceneFrom` reads it back.
It holds:

- The camera transform, projection, focal length, and frustum, at t, t−dt, and t+dt.
- The lights at t, as plain structs. FxGrip stores `FxLight` as raw bytes with a pointer inside;
  OfxGrip stores fields.
- The layer transform, which places the source image as a plane of height 1. It is the identity
  until the layer parameters arrive with the renderer (step 3).

`SpaceMotion` reads the three camera samples, as `FxGripCameraMotionFromCoder` does.

## 4. Platform split

| Layer | Mac | Windows | Linux |
| --- | --- | --- | --- |
| Physics core: FMM, particle variation, motion, interaction, simulation store | core C++ | core C++ | core C++ |
| Scene description and engine seam (`SceneEngine`) | core | core | core |
| Particle and layer-plane renderer | Slang kernels on every backend | same | same |
| Full scene engine | SceneKit, then RealityKit | None (S1) | None (S1) |
| Rigid-body physics | SceneKit and RealityKit physics | None (S1) | None (S1) |

- The core port replaces `simd` with small `Vec3`, `Quat`, and `Mat4` types in core, and
  libdispatch with `ThreadingService::parallelFor`.
- `SceneEngine` mirrors `FxGripSpaceEffect`'s override points: encode engine state into the
  snapshot, build the scene from the snapshot, render into the destination, and install a
  simulation store.
- The kernel renderer draws what FxGrip itself draws: the layer plane and billboard particles,
  with depth. It runs on CPU, Metal, CUDA, and OpenCL through the existing kernel engine, so a
  particle effect works on every host and platform.
- The Mac engines live in the Mac module. SceneKit is an Objective-C API that OfxGrip can call
  without defining classes. FxGrip's `FxGripParticleSystem` subclass becomes a configured
  `SCNParticleSystem` with block modifiers. RealityKit is Swift, so it waits on decision 7 in the
  decisions log (class and module names in a shared process).
- SceneKit renders into a Metal texture. Resolve hands OfxGrip Metal buffers, so the engine blits
  the texture into the destination buffer on the host's queue.

**Decision S1: the full scene engine on Windows and Linux.** Decided 2026-12-06: none.

- Windows and Linux get the kernel renderer for particles and the layer plane.
- Authored scenes and rigid bodies stay Mac-only.
- `makeSceneKitEngine` returns null off the Mac. An effect given it draws its particles and
  layer plane with the kernel renderer there, on CPU frames.
- The options set aside were a third-party engine (Filament or bgfx, Jolt) and OfxGrip's own
  mesh renderer and rigid-body solver. Each adds a large dependency or a large body of new code.

## 5. Determinism

The physics core is ported to give the same bits on every platform and machine:

- The near-field kernel uses an exact `1 / sqrt`. FxGrip uses `simd_rsqrt`, a hardware estimate
  that differs between arm64 and x86_64.
- The parallel split is a fixed task count. FxGrip splits by the core count, so its partition
  changes from machine to machine.
- The physics sources compile with floating-point contraction off.
- Each FxGrip test that compares against a direct O(N²) sum ports with its tolerance. Two tests
  pin a hash of the output bits on every CI platform: a fixed multipole evaluation (`Fmm`) and
  a fixed particle run under gravity (`ParticleSystem`).

Consequences:

- A particle simulation replays identically on Mac, Windows, and Linux.
- Rigid-body results from SceneKit or RealityKit depend on Apple's engines. A bake records them,
  and the bake replays anywhere. A live rigid-body simulation does not move between platforms.
- OfxGrip does not replay FxGrip's simulations bit for bit. The hosts differ, so no document
  carries a simulation from one to the other.

## 6. Persistence

- The bake is a `FrameData` keyed by step index. Each record maps a body name to its 4×4
  transform as 16 little-endian floats, FxGrip's layout with a fixed byte order.
- The bake saves through the persistence service under its own key, as the analysis store does,
  and spills large records to the cache folder.
- The signature of the inputs that shaped the simulation is stored with the bake. A render whose
  signature differs drops the bake. FxGrip stores the signature but never checks it.
- FxGrip reads the bake once and never writes it back to the parameter. OfxGrip writes it when
  the host syncs private data and at flush, under the store's lock, so a save never reads a step
  a render thread is writing.
- Particle state is not baked. It re-simulates from the start time, with a cache of steps in
  memory, as FxGrip does.

## 7. Order

1. Port the physics core to C++ with its tests: FMM, particle variation, motion, interaction,
   simulation store. No host or engine involved. Done.
2. Add the scene snapshot and the camera and light parameter set. Probe Nuke and Natron for a
   host camera. Done: `Scene`, `SceneCapture`, and `addSceneParameters`. The adapter fetches
   `NukeOfxCameraSuite`, and HostDump 1.8.1 logs it as `camera=` on its suites line. Natron 2.5
   answers `camera=0` (2026-12-06, Windows). A HostDump run in Nuke decides the host route.
3. Add `SceneEngine` and the kernel renderer for the layer plane and particles. Port FxGrip's
   particle system as engine-neutral C++ (`FxGripRealityKitParticleSystem`'s simulation is plain
   Swift over the C core and ports directly). Done: `ParticleSystem`, `ParticleField`,
   `SceneEngine`, the CPU reference engine `CpuSceneEngine`, and the kernel renderer
   `kernels/GripScene.slang` with `KernelSceneEngine`. Both engines draw from one
   `SceneRaster`, which places and sorts the sprites on the CPU. The kernel contract carries
   constants and textures, so the kernel reads the sprites from a float texture, three texels per
   sprite. A particle draws as a square, a disc, or a soft disc (`ParticleShape`). The kernel's PTX comes from the Windows machine's CUDA 12.8 toolkit. The effect base
   is done: `SpaceEffect` declares the scene parameters and renders through the scene kernel on
   CPU, Metal, CUDA, and OpenCL frames. OpenCL runs `kernels/GripScene.cl`. Its `ParticleEmitter` keeps checkpoints of an instance's
   simulation, so frames render in any order with the particles of a straight run.
4. Add the bake and its persistence. Done: `PhysicsBakeExtension`.
5. Add the SceneKit engine in the Mac module. Done: `makeSceneKitEngine` builds a scene per
   render with the camera, the lights, the layer plane, the particles as camera-facing quads, and
   the content a `SceneKitContent` hook adds, and renders it on the system's Metal device.
   `SceneKitPhysics` simulates the scene's physics world from a start time, or from the source's first
   frame (`SpaceStage::startSimulationAtSource`), in fixed steps, so a
   frame shows the same poses in any order, and stores each step's body poses in the simulation
   store for replay. `installSceneKitInteractionField` and `setSceneKitParticleInteraction` put
   the inter-particle force on SceneKit's own particle systems, over core's `InteractionField`
   and `ParticleInteractionStep`. A `SpaceEffectFactory` given a scene engine maker
   (`setSceneEngineMaker`) gives each instance its own engine, which is FxGrip's
   `FxGripSceneKitEffect` with the SceneKit engine; such an effect renders CPU frames only.
6. Add the RealityKit engine after decision 7, with its post pass (motion blur and depth of field)
   as Slang kernels so every platform gets it.
7. Decision S1. Done: Windows and Linux keep the kernel renderer, and full scenes stay Mac-only.
