// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Nuke.hpp
	@brief What Nuke adds to OpenFX, for a native effect: planes, views, transforms in place of
	       images, the layout of the controls, and cameras.

	Introduced in OfxGrip 0.5.0. Natron has all of it except the cameras. Every call is safe on every
	host. On a host without an extension a declaration has no effect and a question answers nothing.
*/
#pragma once

#include <ofxgrip/core/Transform2D.hpp>
#include <ofxgrip/ofx/api/NukeExtensions.hpp>
#include <ofxgrip/ofx/components/Component.hpp>
#include <ofxgrip/ofx/effect/EffectDescriptor.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN
namespace nuke {

/*! Whether an effect can read and render more than the color of a clip. Nuke has the five planes
    `NukeExtensions.hpp` names (Q-NUKE-004). Natron has any plane. */
bool hasPlanes(const HostProfile& host) noexcept;
/*! Whether an effect can read another view than the rendered one. */
bool hasViews(const HostProfile& host) noexcept;
/*! Whether the host states that it takes a matrix in place of an image. Nuke states it and never
    asks for one (Q-NUKE-003), so an effect always has a render too. */
bool hasTransforms(const HostProfile& host) noexcept;
bool hasCameras(const HostProfile& host) noexcept;

// ---- planes -------------------------------------------------------------------------------------------

/*! What becomes of the planes an effect does not render. */
enum class PassThrough : std::uint8_t {
	Block = 0,  /*!< The output lacks them. */
	Copy,       /*!< The host copies them from the clip `Planes` names. */
	/*! The host renders every plane, one render each, and the effect reads and writes it as it does
	    the color. Natron has it. */
	RenderEach,
};

/*! Declares that the effect renders planes. The framework renders a frame per plane, and
    `RenderFrame::plane` names it. With `RenderEach` the effect needs no `Planes`. */
void declarePlanes(EffectDescriptor& effect, PassThrough others = PassThrough::Copy);
/*! The planes a clip has. Only the color where the host does not tell. */
std::vector<std::string> planes(const ClipInstance& clip);

struct PlaneNeeds {
	/*! The planes the effect reads of each input clip, and under `kClipOutput` the ones it renders. */
	std::map<std::string, std::vector<std::string>> clips;
	/*! The clip the other planes are copied from. Empty copies none. */
	std::string passThroughClip;
	std::optional<Time> passThroughTime;
	std::optional<int> passThroughView;
};

/*! Tells the host the planes an effect reads and renders. Nuke does not ask (Q-NUKE-004). */
class Planes final : public Component {
public:
	using Answer = std::function<PlaneNeeds(ImageEffect& effect, const RenderSnapshot& snapshot)>;
	explicit Planes(Answer answer) : answer_(std::move(answer)) {}
	std::optional<Error> hostAction(ImageEffect& effect, std::string_view action, const PropertySet& in, const PropertySet& out) override;

private:
	Answer answer_;
};

// ---- views --------------------------------------------------------------------------------------------

/*! Whether the output is the same in every view. */
enum class ViewInvariance : std::uint8_t {
	None = 0,
	RenderedPlanes,  /*!< The planes the effect renders are. */
	AllPlanes,       /*!< The planes the host copies are too. */
};

/*! Declares that the effect uses views. Without it Nuke does not state the rendered view
    (Q-NUKE-023), and `view` answers 0. */
void declareViews(EffectDescriptor& effect, ViewInvariance invariance = ViewInvariance::None);
/*! The view of a render. */
int view(const RenderArgs& args) noexcept;
/*! The number of views of the project. 1 where the host does not tell. */
int viewCount(const ImageEffect& effect);
/*! Empty where the host does not tell. */
std::string viewName(const ImageEffect& effect, int view);
/*! The region of a clip in another view. */
std::optional<RectD> regionOfDefinition(const ImageEffect& effect, std::string_view clip, Time time, int view);

/*! Frames of one view. */
struct ViewFrames {
	FrameRange frames;
	int view{0};
};

/*! Tells the host the frames and the views an effect reads of each clip. A host asks it in place of
    frames-needed when the effect declares views. */
class Views final : public Component {
public:
	using Answer = std::function<std::map<std::string, std::vector<ViewFrames>>(ImageEffect& effect, Time time, int view, const RenderSnapshot& snapshot)>;
	explicit Views(Answer answer) : answer_(std::move(answer)) {}
	std::optional<Error> hostAction(ImageEffect& effect, std::string_view action, const PropertySet& in, const PropertySet& out) override;

private:
	Answer answer_;
};

// ---- transforms ----------------------------------------------------------------------------------------

/*! Declares that a matrix can stand for the output. */
void declareTransforms(EffectDescriptor& effect);

/*! Gives the host the effect's matrix, so a chain of transforms is resampled once. The host renders
    the effect instead for a field, for a frame `answer` gives no matrix for, and while another
    component changes the output. */
class Transforms final : public Component {
public:
	/*! From a point of the clip to where it goes, in canonical coordinates. */
	using Answer = std::function<std::optional<Transform2D>(ImageEffect& effect, const RenderSnapshot& snapshot)>;
	explicit Transforms(Answer answer, std::string clip = kClipSource) : answer_(std::move(answer)), clip_(std::move(clip)) {}
	std::optional<Error> hostAction(ImageEffect& effect, std::string_view action, const PropertySet& in, const PropertySet& out) override;

private:
	Answer answer_;
	std::string clip_;
};

// ---- the control panel ---------------------------------------------------------------------------------

/*! What follows a parameter in the panel. */
enum class Layout : std::uint8_t {
	NewLine = 0,
	Divider,
	SameLine,
};

/*! For `ParamBuilder::extension`. */
ExtensionProperty layout(Layout next);
/*! The pixels before the next parameter of the same line. */
ExtensionProperty layoutPadding(int pixels);
/*! Shows a group as a tab. */
ExtensionProperty tab();

// ---- cameras ------------------------------------------------------------------------------------------

struct Camera {
	enum class Projection : std::uint8_t {
		Perspective = 0,
		Orthographic,
		UV,
		Spherical,
	};
	Projection projection{Projection::Perspective};
	/*! In millimeters. */
	double focalLength{50};
	Point2D aperture{24.576, 18.672};
	double nearPlane{0.1};
	double farPlane{10000};
	Point2D windowTranslate{0, 0};
	Point2D windowScale{1, 1};
	double windowRoll{0};
	double focalPoint{2};
	/*! From the camera to the world, as the host states the 16 numbers. */
	std::array<double, 16> position{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
	bool operator==(const Camera&) const = default;
};

/*! A camera input. */
class CameraInput final : public Component {
public:
	explicit CameraInput(std::string name = "Camera", std::string label = {}) : name_(std::move(name)), label_(std::move(label)) {}
	const std::string& name() const noexcept { return name_; }
	/*! Reads the camera from the host. Nothing while the input is unconnected. */
	std::optional<Camera> at(const ImageEffect& effect, Time time, int view = 0) const;
	/*! The camera of the frame a render reads. */
	std::optional<Camera> in(const RenderSnapshot& snapshot) const;

	Error describeToHost(const Suites& suites, OfxImageEffectHandle descriptor) override;
	void buildSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder) override;

private:
	std::string key() const { return "ofxgrip.nuke.camera." + name_; }
	std::string name_;
	std::string label_;
};

}  // namespace nuke
OFXGRIP_NAMESPACE_END
