// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/ext/Nuke.hpp>

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/ofx/api/Names.hpp>
#include <ofxgrip/ofx/effect/Replies.hpp>

#include <algorithm>
#include <cmath>

OFXGRIP_NAMESPACE_BEGIN
namespace nuke {

namespace {

const PlaneSuiteV2* viewSuite(const Suites& suites) noexcept
{
	return suites.planesV2;
}

/*! What an extension's action reads. */
RenderSnapshot snapshotOf(ImageEffect& effect, const PropertySet& in)
{
	RenderMoment moment;
	moment.time = in.getDouble(kOfxPropTime, 0.0, 0);
	const std::vector<double> scale = in.getDoubles(kOfxImageEffectPropRenderScale);
	const Point2D hostScale = scale.size() == 2 && scale[0] > 0 && scale[1] > 0 ? Point2D{scale[0], scale[1]} : Point2D{1, 1};
	moment.renderScale = toEffectScale(hostScale, effect.host().canonicalScale());
	moment.view = in.getInt(kPropView, 0, 0);
	return effect.snapshotAt(moment);
}

}  // namespace

bool hasPlanes(const HostProfile& host) noexcept
{
	return host.capabilities.multiPlanar && (host.suites.planesV1 || host.suites.planesV2);
}

bool hasViews(const HostProfile& host) noexcept
{
	return host.suites.planesV2;
}

bool hasTransforms(const HostProfile& host) noexcept
{
	return host.capabilities.canTransform;
}

bool hasCameras(const HostProfile& host) noexcept
{
	return host.suites.camera;
}

// ---- planes -------------------------------------------------------------------------------------------

void declarePlanes(EffectDescriptor& effect, PassThrough others)
{
	if (others != PassThrough::RenderEach) {
		effect.extensionProperties.push_back({kPropMultiPlanar, 1, &hasPlanes});
	}
	effect.extensionProperties.push_back({kPropPassThroughComponents, static_cast<int>(others), &hasPlanes});
}

std::vector<std::string> planes(const ClipInstance& clip)
{
	std::vector<std::string> present = clip.properties().raw().getStrings(kClipPropPlanesPresent);
	return present.empty() ? std::vector<std::string>{kPlaneColour} : present;
}

std::optional<Error> Planes::hostAction(ImageEffect& effect, std::string_view action, const PropertySet& in, const PropertySet& out)
{
	if (action != kActionGetClipComponents) {
		return std::nullopt;
	}
	const PlaneNeeds needs = answer_(effect, snapshotOf(effect, in));
	for (const auto& [clip, names] : needs.clips) {
		if (Error e = out.setStrings((kPropNeededPlanesPrefix + clip).c_str(), names)) {
			return e;
		}
	}
	if (needs.passThroughClip.empty()) {
		return Error::none();
	}
	if (Error e = out.setString(kPropPassThroughClip, needs.passThroughClip)) {
		return e;
	}
	if (needs.passThroughTime) {
		out.trySetDouble(kPropPassThroughTime, *needs.passThroughTime);
	}
	if (needs.passThroughView) {
		out.trySetInt(kPropPassThroughView, *needs.passThroughView);
	}
	return Error::none();
}

// ---- views --------------------------------------------------------------------------------------------

void declareViews(EffectDescriptor& effect, ViewInvariance invariance)
{
	effect.extensionProperties.push_back({kPropViewAware, 1, &hasPlanes});
	effect.extensionProperties.push_back({kPropViewInvariance, static_cast<int>(invariance), &hasPlanes});
}

int view(const RenderArgs& args) noexcept
{
	return args.nukeView;
}

int viewCount(const ImageEffect& effect)
{
	const PlaneSuiteV2* suite = viewSuite(effect.host().suites());
	int count = 0;
	if (suite == nullptr || suite->getViewCount == nullptr || suite->getViewCount(effect.host().handle(), &count) != kOfxStatOK) {
		return 1;
	}
	return std::max(count, 1);
}

std::string viewName(const ImageEffect& effect, int view)
{
	const PlaneSuiteV2* suite = viewSuite(effect.host().suites());
	const char* name = nullptr;
	if (suite == nullptr || suite->getViewName == nullptr || suite->getViewName(effect.host().handle(), view, &name) != kOfxStatOK || name == nullptr) {
		return {};
	}
	return name;
}

std::optional<RectD> regionOfDefinition(const ImageEffect& effect, std::string_view clip, Time time, int view)
{
	const PlaneSuiteV2* suite = viewSuite(effect.host().suites());
	OfxImageClipHandle handle = effect.host().clipHandle(std::string(clip));
	OfxRectD r{};
	if (suite == nullptr || suite->clipGetRegionOfDefinition == nullptr || handle == nullptr || suite->clipGetRegionOfDefinition(handle, time, view, &r) != kOfxStatOK) {
		return std::nullopt;
	}
	const double k = effect.host().canonicalScale();
	return RectD{r.x1 * k, r.y1 * k, r.x2 * k, r.y2 * k};
}

std::optional<Error> Views::hostAction(ImageEffect& effect, std::string_view action, const PropertySet& in, const PropertySet& out)
{
	if (action != kActionGetFrameViewsNeeded) {
		return std::nullopt;
	}
	const RenderSnapshot snapshot = snapshotOf(effect, in);
	for (const auto& [clip, ranges] : answer_(effect, snapshot.info().time, snapshot.info().view, snapshot)) {
		std::vector<double> numbers;
		for (const ViewFrames& range : ranges) {
			numbers.insert(numbers.end(), {range.frames.first, range.frames.last, static_cast<double>(range.view)});
		}
		if (Error e = out.setDoubles((kPropFrameRangeViewPrefix + clip).c_str(), numbers)) {
			return e;
		}
	}
	return Error::none();
}

// ---- transforms ----------------------------------------------------------------------------------------

void declareTransforms(EffectDescriptor& effect)
{
	effect.extensionProperties.push_back({kPropCanTransform, 1, &hasTransforms});
}

std::optional<Error> Transforms::hostAction(ImageEffect& effect, std::string_view action, const PropertySet& in, const PropertySet& out)
{
	if (action != kActionGetTransform) {
		return std::nullopt;
	}
	Field field = Field::None;
	parseOfxField(in.getString(kOfxImageEffectPropFieldToRender, std::string(kOfxImageFieldNone), 0), field);
	const RenderSnapshot snapshot = snapshotOf(effect, in);
	if ((field != Field::None && field != Field::Both) || effect.componentsChangeRender(snapshot)) {
		return std::nullopt;
	}
	const std::optional<Transform2D> matrix = answer_(effect, snapshot);
	if (!matrix) {
		return std::nullopt;
	}
	const double aspect = effect.clip(kClipOutput).pixelAspect();
	const Point2D scale = snapshot.info().renderScale;
	const Transform2D pixels = matrix->inScale({scale.x / (aspect > 0 ? aspect : 1.0), scale.y});
	if (Error e = out.setString(kOfxPropName, clip_)) {
		return e;
	}
	return out.setDoubles(kPropMatrix, {pixels.m.begin(), pixels.m.end()});
}

// ---- the control panel ---------------------------------------------------------------------------------

ExtensionProperty layout(Layout next)
{
	return {kParamPropLayoutHint, static_cast<int>(next)};
}

ExtensionProperty layoutPadding(int pixels)
{
	return {kParamPropLayoutPadWidth, pixels};
}

ExtensionProperty tab()
{
	return {kParamPropGroupIsTab, 1};
}

// ---- cameras ------------------------------------------------------------------------------------------

Error CameraInput::describeToHost(const Suites& suites, OfxImageEffectHandle descriptor)
{
	if (suites.camera == nullptr || suites.camera->cameraDefine == nullptr) {
		return Error::none();
	}
	OfxPropertySetHandle handle = nullptr;
	if (Error e = statusToError(suites.camera->cameraDefine(descriptor, name_.c_str(), &handle), "cameraDefine")) {
		return e.with("camera", name_);
	}
	const PropertySet properties(suites.property, handle);
	properties.trySetString(kOfxPropLabel, sanitizeLabel(label_.empty() ? name_ : label_, true));
	properties.trySetInt(kOfxImageClipPropOptional, 1);
	return Error::none();
}

std::optional<Camera> CameraInput::at(const ImageEffect& effect, Time time, int view) const
{
	const Suites& suites = effect.host().suites();
	const CameraSuiteV1* suite = suites.camera;
	CameraHandle handle = nullptr;
	OfxPropertySetHandle properties = nullptr;
	if (suite == nullptr || suite->cameraGetHandle == nullptr || suite->cameraGetParameter == nullptr || suite->cameraGetHandle(effect.host().handle(), name_.c_str(), &handle, &properties) != kOfxStatOK || handle == nullptr) {
		return std::nullopt;
	}
	if (PropertySet(suites.property, properties).getInt(kOfxImageClipPropConnected, 1, 0) == 0) {
		return std::nullopt;
	}
	const auto read = [&](const char* name, double* values, int count) { return suite->cameraGetParameter(handle, name, time, view, values, count) == kOfxStatOK; };
	Camera camera;
	// Every camera has a position. An input the host reports as connected can have no camera.
	if (!read(kCameraPositionMatrix, camera.position.data(), static_cast<int>(camera.position.size()))) {
		return std::nullopt;
	}
	double projection = 0;
	if (read(kCameraProjection, &projection, 1)) {
		camera.projection = static_cast<Camera::Projection>(std::clamp(static_cast<int>(std::lround(projection)), 0, 3));
	}
	read(kCameraFocalLength, &camera.focalLength, 1);
	read(kCameraHorizontalAperture, &camera.aperture.x, 1);
	read(kCameraVerticalAperture, &camera.aperture.y, 1);
	read(kCameraNear, &camera.nearPlane, 1);
	read(kCameraFar, &camera.farPlane, 1);
	double pair[2] = {0, 0};
	if (read(kCameraWindowTranslate, pair, 2)) {
		camera.windowTranslate = {pair[0], pair[1]};
	}
	if (read(kCameraWindowScale, pair, 2)) {
		camera.windowScale = {pair[0], pair[1]};
	}
	read(kCameraWindowRoll, &camera.windowRoll, 1);
	read(kCameraFocalPoint, &camera.focalPoint, 1);
	return camera;
}

void CameraInput::buildSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder)
{
	const std::optional<Camera> camera = at(effect, builder.info().time, builder.info().view);
	if (!camera) {
		return;
	}
	Bytes bytes;
	ByteWriter writer(bytes);
	writer.u8(static_cast<std::uint8_t>(camera->projection));
	for (double number : {camera->focalLength, camera->aperture.x, camera->aperture.y, camera->nearPlane, camera->farPlane, camera->windowTranslate.x, camera->windowTranslate.y, camera->windowScale.x, camera->windowScale.y, camera->windowRoll, camera->focalPoint}) {
		writer.f64(number);
	}
	for (double number : camera->position) {
		writer.f64(number);
	}
	builder.setExtra(key(), std::move(bytes));
}

std::optional<Camera> CameraInput::in(const RenderSnapshot& snapshot) const
{
	const Bytes* bytes = snapshot.extra(key());
	if (bytes == nullptr) {
		return std::nullopt;
	}
	ByteReader reader(*bytes);
	Camera camera;
	std::uint8_t projection = 0;
	bool whole = reader.u8(projection);
	for (double* number : {&camera.focalLength, &camera.aperture.x, &camera.aperture.y, &camera.nearPlane, &camera.farPlane, &camera.windowTranslate.x, &camera.windowTranslate.y, &camera.windowScale.x, &camera.windowScale.y, &camera.windowRoll, &camera.focalPoint}) {
		whole = whole && reader.f64(*number);
	}
	for (double& number : camera.position) {
		whole = whole && reader.f64(number);
	}
	camera.projection = static_cast<Camera::Projection>(projection);
	return whole ? std::optional(camera) : std::nullopt;
}

}  // namespace nuke
OFXGRIP_NAMESPACE_END
