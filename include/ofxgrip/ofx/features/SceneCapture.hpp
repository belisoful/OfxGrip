// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SceneCapture.hpp
	@brief The feature that gives an effect a camera and lights as parameters, and puts them into
	       every render snapshot.

	Introduced in OfxGrip 0.5.0. OpenFX has no camera or light API, so the feature declares them as
	parameters, and every one animates.

	- The camera group holds a position, a target, a roll, a focal length on a 24 mm sensor height,
	  and the near and far planes. The default frames the unit-height layer plane exactly.
	- Each light group holds a kind (Off by default), a color, an intensity, a position, a target
	  the light points at, and a spot's cone and falloff angles. A light shows the controls its kind
	  uses.

	At each snapshot the feature reads the parameters at the render time and the camera one frame on
	each side, and stores the encoded `SceneSnapshot`. `sceneFrom` reads it back. A parameter the
	effect lacks keeps the `SceneSnapshot` default.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/ofx/effect/RenderSnapshot.hpp>
#include <ofxgrip/core/Scene.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/ofx/components/Component.hpp>
#include <ofxgrip/ofx/features/Visibility.hpp>

#include <optional>
#include <string>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! The most light groups a scene has. Introduced in OfxGrip 0.5.0. */
inline constexpr unsigned kMaximumSceneLightParameters = 8;

/*! The name of a scene parameter: `camera` and the capitalized field for the camera
    (`cameraFocalLength`), and `light<n>` and the field for light `n`, counted from 1
    (`light2Kind`). Introduced in OfxGrip 0.5.0. */
std::string sceneParameterKey(std::string_view field, unsigned light = 0);

/*! The scene in a render snapshot, or nothing when it carries none or it is unreadable.
    Introduced in OfxGrip 0.5.0. */
std::optional<SceneSnapshot> sceneFrom(const RenderSnapshot& snapshot);

/*! What a `SceneCapture` declares. Introduced in OfxGrip 0.5.0. */
struct SceneCaptureOptions {
	/*! Without one the scene has the default camera. */
	bool camera{true};
	/*! At most `kMaximumSceneLightParameters`. */
	unsigned lights{0};
};

class SceneCapture : public Component {
public:
	/*! The key of the encoded scene among the render snapshot's extras. */
	static constexpr std::string_view kSnapshotKey = "ofxgrip.scene";

	/*! Declares the camera and `lightCount` lights, at most `kMaximumSceneLightParameters`. */
	explicit SceneCapture(unsigned lightCount) : SceneCapture(SceneCaptureOptions{true, lightCount}) {}
	explicit SceneCapture(SceneCaptureOptions options);

	void describe(ContextDescriptor& context) override;
	Error created(ImageEffect& effect) override { return visibility_.created(effect); }
	void destroyed(ImageEffect& effect) noexcept override { visibility_.destroyed(effect); }
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override { return visibility_.changed(effect, change); }
	Error syncPrivateData(ImageEffect& effect) override { return visibility_.syncPrivateData(effect); }
	void buildSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder) override;

private:
	SceneCaptureOptions options_;
	Visibility visibility_;
};

OFXGRIP_NAMESPACE_END
