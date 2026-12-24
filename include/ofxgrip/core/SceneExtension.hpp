// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SceneExtension.hpp
	@brief The camera and light parameters of a 3D Space effect, and the extension that captures
	       them into the render snapshot.

	Introduced in OfxGrip 0.5.0. FxGrip reads the host's camera and lights. OpenFX has no camera or
	light API, so a Space effect declares them as parameters with `addSceneParameters`, and every
	one animates.

	- The camera group holds a position, a target, a roll, a focal length on a 24 mm sensor height,
	  and the near and far planes. The default frames the unit-height layer plane exactly.
	- Each light group holds a kind (Off by default), a color, an intensity, a position, a target
	  the light points at, and a spot's cone and falloff angles.

	The effect base loads `SceneExtension` when the manifest sets the `scene` property, which
	`addSceneParameters` does. At each snapshot build it reads the parameters at the render time
	and one frame on each side, and stores the encoded `SceneSnapshot`. A parameter the manifest
	lacks keeps the `SceneSnapshot` default.
*/
#pragma once

#include <ofxgrip/core/Extension.hpp>
#include <ofxgrip/core/Manifest.hpp>
#include <ofxgrip/core/Parameters.hpp>
#include <ofxgrip/core/RenderSnapshot.hpp>
#include <ofxgrip/core/Scene.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The most light groups `addSceneParameters` declares. Introduced in OfxGrip 0.5.0. */
inline constexpr unsigned kMaximumSceneLightParameters = 8;
/*! The number of parameter IDs `addSceneParameters` uses for `lightCount` lights.
    Introduced in OfxGrip 0.5.0. */
constexpr ParameterId sceneParameterCount(unsigned lightCount) noexcept
{
	return 7 + 8 * static_cast<ParameterId>(lightCount);
}

/*! Appends the camera group and `lightCount` light groups (at most
    `kMaximumSceneLightParameters`) to the manifest with consecutive IDs from `firstId`, and sets
    the `scene` property. Returns the first ID after them. Introduced in OfxGrip 0.5.0. */
ParameterId addSceneParameters(EffectManifest& manifest, ParameterId firstId, unsigned lightCount);

/*! The parameter key of a scene parameter: `camera` and the capitalized field for the camera
    (`cameraFocalLength`), and `light<n>` and the field for light `n`, counted from 1
    (`light2Kind`). Introduced in OfxGrip 0.5.0. */
std::string sceneParameterKey(std::string_view field, unsigned light = 0);

/*! Reads the scene at a time from the scene parameters. `frameRate` sets the spacing of the
    camera samples. Introduced in OfxGrip 0.5.0. */
Error captureScene(ParameterService& parameters, Time time, double frameRate, SceneSnapshot& out);

/*! The scene in a render snapshot, or nothing when it carries none or it is unreadable.
    Introduced in OfxGrip 0.5.0. */
std::optional<SceneSnapshot> sceneFrom(const RenderSnapshot& snapshot);

/*! The extension. Introduced in OfxGrip 0.5.0. */
class SceneExtension final : public Extension {
public:
	/*! The key of the encoded scene among the render snapshot's extras. */
	static constexpr std::string_view kSnapshotKey = "ofxgrip.scene";

	std::string name() const override { return "Scene"; }
	std::vector<EventId> interests() const override { return {EventId::BuildSnapshot}; }
	void handle(Event& event) override;
};

OFXGRIP_NAMESPACE_END
