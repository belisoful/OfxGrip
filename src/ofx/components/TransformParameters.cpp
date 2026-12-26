// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/components/TransformParameters.hpp>

#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <numbers>

OFXGRIP_NAMESPACE_BEGIN

Transform2D TransformParameters::matrix(const RenderSnapshot& snapshot) const
{
	Point2D scale = scale_.in(snapshot, {1, 1});
	if (uniform_.in(snapshot, true)) {
		scale.y = scale.x;
	}
	const Transform2D around = Transform2D::rotation(rotate_.in(snapshot)) * Transform2D::skew(skew_.in(snapshot)) * Transform2D::scaling(scale);
	if (around.isIdentity(0)) {
		// The center does not enter, so a translation by whole pixels stays exact.
		return Transform2D::translation(translate_.in(snapshot));
	}
	return Transform2D::translation(translate_.in(snapshot)) * around.about(center_.in(snapshot));
}

void TransformParameters::describe(ContextDescriptor& context)
{
	ParamSetDescriptor& params = context.params();
	translate_ = params.addDouble2D("translate").label("Translate").doubleType(DoubleType::XY).defaultValue({0, 0}).displayRange({-1000, -1000}, {1000, 1000}).parent(options_.parent);
	rotate_ = params.addDouble("rotate").label("Rotate").hint("Counterclockwise, in degrees").doubleType(DoubleType::Angle).defaultValue(0).displayRange(-180, 180).parent(options_.parent);
	scale_ = params.addDouble2D("scale").label("Scale").doubleType(DoubleType::Scale).defaultValue({1, 1}).displayRange({0, 0}, {10, 10}).increment(0.01).dimensionLabels({"x", "y"}).parent(options_.parent);
	uniform_ = params.addBoolean("uniformScale").label("Uniform").hint("Scales both directions by the first number").defaultValue(true).parent(options_.parent);
	if (options_.skew) {
		skew_ = params.addDouble2D("skew").label("Skew").defaultValue({0, 0}).displayRange({-1, -1}, {1, 1}).increment(0.01).dimensionLabels({"x", "y"}).parent(options_.parent);
	}
	center_ = params.addDouble2D("center").label("Center").doubleType(DoubleType::XYAbsolute).defaultCoordinates(CoordinateSystem::Normalised).defaultValue({0.5, 0.5}).parent(options_.parent);
}

std::unique_ptr<OverlayControl> TransformParameters::createOverlay(ImageEffect&, OverlayParameters& parameters)
{
	if (!options_.overlay) {
		return nullptr;
	}
	auto control = std::make_unique<OverlayControl>(parameters);
	auto dial = std::make_unique<AngleDialPart>(1, center_.id, rotate_.id);
	dial->radiansPerUnit = std::numbers::pi / 180.0;
	control->addPart(std::move(dial));
	control->addPart(std::make_unique<PointHandlePart>(2, center_.id));
	return control;
}

OFXGRIP_NAMESPACE_END
