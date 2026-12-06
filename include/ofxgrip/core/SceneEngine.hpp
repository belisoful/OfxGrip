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
	  premultiplied color. Four fixed samples per pixel smooth its edges.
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
#include <ofxgrip/core/Scene.hpp>
#include <ofxgrip/core/SimulationStore.hpp>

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

/*! The reference engine. Introduced in OfxGrip 0.5.0. */
class CpuSceneEngine final : public SceneEngine {
public:
	std::string name() const override { return "CPU"; }
	Error render(const SceneRenderRequest& request) override;
};

OFXGRIP_NAMESPACE_END
