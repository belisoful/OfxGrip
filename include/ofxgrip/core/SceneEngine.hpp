// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SceneEngine.hpp
	@brief The seam a 3D Space render engine fills, and the CPU reference engine.

	Introduced in OfxGrip 0.5.0. This is the render half of FxGrip's `FxGripSpaceEffect`: an engine
	receives the captured scene, the source image, and the particles to draw, and renders the
	frame. `CpuSceneEngine` draws what FxGrip itself draws, on every platform:

	- The source layer is a plane of height 1 and the source's aspect at the scene's
	  `layerTransform`, facing +Z. Each destination pixel casts a ray from the camera and samples
	  the source bilinearly where the ray meets the plane.
	- A particle is a camera-facing square of its size, turned by its angle, and colored by its
	  premultiplied color. Its shape fills the square or the circle inside it. Four fixed samples
	  per pixel smooth its edges.
	- Particles and the layer composite back to front per pixel with "over", so a particle behind
	  the layer hides where the layer is opaque.

	The camera's projection fills the destination's region of definition. Everything nearer than
	the near plane or beyond the far plane is clipped. The kernel renderer checks itself against
	this engine.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/ParticleSystem.hpp>
#include <ofxgrip/core/InteractionField.hpp>
#include <ofxgrip/core/Scene.hpp>
#include <ofxgrip/core/SimulationStore.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! A particle as the renderer draws it, in world space. Introduced in OfxGrip 0.5.0. */
struct ParticleSprite {
	Float3 position;
	/*! The side of the square, in world units. */
	float size{0.1f};
	/*! The turn of the square in the image plane, in radians. */
	float angle{0};
	/*! Linear RGBA, not premultiplied. */
	Float4 color{1, 1, 1, 1};
	/*! What the sprite fills of the square. */
	ParticleShape shape{ParticleShape::Square};
	bool operator==(const ParticleSprite&) const = default;
};

/*! Appends a system's live particles as sprites, placed in the world by `systemToWorld`, with the
    end size and color blended in. Introduced in OfxGrip 0.5.0. */
void appendSprites(const ParticleSystem& system, const Float4x4& systemToWorld, std::vector<ParticleSprite>& out);

/*! One frame for an engine to render. Introduced in OfxGrip 0.5.0. */
struct SceneRenderRequest {
	SceneSnapshot scene;
	/*! The source layer. An invalid view draws no layer. */
	ImageView source;
	/*! Whether the layer plane is drawn. FxGrip's `rendersSourceLayerPlane`. */
	bool drawsLayer{true};
	std::vector<ParticleSprite> particles;
	/*! The frame to render. Every pixel in its bounds is written. */
	ImageView destination;
	/*! The render time in seconds. An engine with a simulation advances it to this time. */
	double time{0};
	/*! The signature of the simulation: what its steps follow from beyond the time, such as the bodies, the
	    gravity, and the initial conditions. An engine that keeps steps drops them when the signature
	    changes. Without one, the engine keeps the steps until the store's owner drops them. */
	std::optional<std::string> simulation{};
	/*! The time in seconds the simulation starts from, in place of the engine's own start
	    (`SceneKitPhysics::startTime`). An engine that keeps steps keeps them for this start only. */
	std::optional<double> simulationStart{};
};

/*! A sprite placed in destination pixels. Introduced in OfxGrip 0.5.0. */
struct PlacedSprite {
	float depth{0};    /*!< The distance in front of the camera. */
	float centerX{0};  /*!< The center in destination pixel space, y up. */
	float centerY{0};
	float half{0};     /*!< Half the side, in destination pixels along y. */
	float cosine{1};
	float sine{0};
	Float4 color;      /*!< Premultiplied and clamped to [0, 1]. */
	ParticleShape shape{ParticleShape::Square};
};

/*! A frame's raster setup, shared by every engine that draws what `CpuSceneEngine` draws.
    Introduced in OfxGrip 0.5.0.
    @discussion A destination pixel's normalized device coordinates are
    `ndc = (pixel + 0.5 - extent origin) / extent size * 2 - 1`. Its ray in the layer's space is
    `rayPerX * ndc.x + rayPerY * ndc.y + rayBase` from `eyeInLayer`. The layer plane is z = 0
    in that space, with x across [-layerWidth / 2, layerWidth / 2] and y across [-0.5, 0.5]. */
struct SceneRaster {
	RectI extent;
	/*! The destination's pixel aspect, which squeezes a sprite along x. */
	float squeeze{1};
	float nearPlane{0};
	float farPlane{0};
	bool drawsLayer{false};
	RectI sourceExtent;
	float layerWidth{1};
	Float3 eyeInLayer;
	Float3 rayPerX;
	Float3 rayPerY;
	Float3 rayBase;
	/*! The visible sprites, back to front. */
	std::vector<PlacedSprite> sprites;
};

/*! Prepares a frame. `source` is the layer's image description, or null to draw no layer. Fails
    with `ErrorCode::Value` when the camera has no projection for the destination's extent.
    Introduced in OfxGrip 0.5.0. */
Error prepareSceneRaster(const SceneSnapshot& scene, const ImageDesc* source, std::span<const ParticleSprite> particles,
                         const ImageDesc& destination, SceneRaster& out);

/*! The seam. Introduced in OfxGrip 0.5.0. */
class SceneEngine {
public:
	virtual ~SceneEngine() = default;
	virtual std::string name() const = 0;
	/*! Backs the engine's rigid-body simulation with `store`. An engine without one returns false,
	    which leaves a bake inert. */
	virtual bool installSimulationStore(SimulationStore& store)
	{
		(void)store;
		return false;
	}
	/*! Renders the frame. */
	virtual Error render(const SceneRenderRequest& request) = 0;
};

/*! Adds content to the SceneKit engine's scene for one render. Introduced in OfxGrip 0.5.0.
    @discussion On macOS `scene` is the render's `SCNScene *` and `cameraNode` its point of view,
    an `SCNNode *`. An Objective-C++ caller casts them with `(__bridge SCNScene *)`. The scene
    belongs to the one render, so the hook adds nodes freely. It runs on render threads and may
    reuse immutable geometry and materials it caches. */
using SceneKitContent = std::function<void(void* scene, void* cameraNode, const SceneRenderRequest& request)>;

/*! The SceneKit engine's rigid-body physics: FxGrip's `FxGripSceneKitPhysicsBackend`.
    Introduced in OfxGrip 0.5.0.
    @discussion A render simulates the scene's physics world from `startTime` to the render time
    in fixed steps, so a frame reproduces the same poses in any order. With a simulation store
    (`SceneEngine::installSimulationStore`, or `sessionCache`), each simulated step's poses of
    the named physics bodies are stored, and a stored step replays without simulating. The content
    hook builds the bodies, so the caller names the simulation in `SceneRenderRequest::simulation`.
    A scene with an `SCNParticleSystem`, with a dynamic body that has no name, or with two bodies of
    one name simulates every time and stores nothing. */
struct SceneKitPhysics {
	bool enabled{false};
	/*! In seconds. A clip's times can begin hours after zero, and a simulation that starts at zero then has
	    as many steps to take. `SceneRenderRequest::simulationStart` states another start for a frame. */
	double startTime{0};
	double timeStep{1.0 / 60.0};
	/*! Caches the steps in memory when no store is installed. */
	bool sessionCache{false};
};

/*! The SceneKit engine: FxGrip's `FxGripSceneKitEffect` engine. Null where SceneKit is absent.
    Introduced in OfxGrip 0.5.0.
    @discussion The engine builds a scene per render: the camera, the scene's lights, the source
    as an unlit plane at the layer transform, the particles as camera-facing quads with their
    shapes, and the content the hook adds. The particles behind the layer at their centers draw
    before it and the rest after it. It renders on the system's Metal device and writes the
    destination's pixels. */
std::unique_ptr<SceneEngine> makeSceneKitEngine(SceneKitContent content = {}, SceneKitPhysics physics = {});

/*! Places an inter-particle force on a SceneKit node: FxGrip's
    `particleInteractionFieldWithInteraction:` and `bindParticleInteractionToParticleSystemsInNode:`.
    Introduced in OfxGrip 0.5.0.
    @discussion `node` is an `SCNNode *`. The call sets the node's `physicsField` to a custom field
    over an `InteractionField` and binds every particle system on the node and its descendants that
    has no interaction of its own. A bound system is both a source and a responder: a pre-dynamics
    modifier records its particles each step, and SceneKit offers the field to its particles. Binding
    moves a system from any field it was bound to.

    - SceneKit offers the field to rigid bodies in range too, and divides the vector by the body's
      mass. Restrict the field with `categoryBitMask` when only particles should respond.
    - The modifier records positions in the system's simulation space and the field receives world
      positions, so a bound system leaves `local` clear.
    - The pre-dynamics stage belongs to the binding.
    @return The number of systems bound. Zero off the Mac. */
std::size_t installSceneKitInteractionField(void* node, const ParticleInteraction& interaction);

/*! Applies an inter-particle force among one SceneKit particle system's own particles: FxGrip's
    `SCNParticleSystem.particleInteraction`. Introduced in OfxGrip 0.5.0.
    @discussion `system` is an `SCNParticleSystem *`. An active interaction installs a pre-dynamics
    modifier that runs `ParticleInteractionStep` each step, unbinds the system from any interaction
    field, and keeps later fields from binding it. Nothing, or an inactive interaction, removes the
    modifier.
    @return Whether a modifier is installed. False off the Mac. */
bool setSceneKitParticleInteraction(void* system, const std::optional<ParticleInteraction>& interaction);

/*! The force state behind a field from `installSceneKitInteractionField`, or null for any other
    `SCNPhysicsField *`. Null off the Mac. Introduced in OfxGrip 0.5.0. */
std::shared_ptr<InteractionField> sceneKitInteractionFieldState(void* field);

/*! The reference engine. Introduced in OfxGrip 0.5.0. */
class CpuSceneEngine final : public SceneEngine {
public:
	std::string name() const override { return "CPU"; }
	Error render(const SceneRenderRequest& request) override;
};

OFXGRIP_NAMESPACE_END
