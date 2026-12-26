// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  TransformParameters.hpp
	@brief The block with the parameters of a two-dimensional transform, and their overlay.

	Introduced in OfxGrip 0.5.0. `TransformEffect` moves an image by its matrix. A generator can move
	what it draws by it.
*/
#pragma once

#include <ofxgrip/core/Transform2D.hpp>
#include <ofxgrip/ofx/components/Component.hpp>
#include <ofxgrip/ofx/effect/ParamDeclaration.hpp>

#include <utility>

OFXGRIP_NAMESPACE_BEGIN

struct TransformParametersOptions {
	bool skew{true};
	/*! Supplies handles for the center and the rotation where the effect declares an overlay. */
	bool overlay{true};
	GroupParam parent{};
};

class TransformParameters : public Component {
public:
	explicit TransformParameters(TransformParametersOptions options = {}) : options_(std::move(options)) {}

	/*! From a point of the image to where it goes, in canonical coordinates. The scale applies
	    first, then the skew, the rotation, and the translation. The first three keep the center in
	    place. */
	Transform2D matrix(const RenderSnapshot& snapshot) const;
	Point2D center(const RenderSnapshot& snapshot) const { return center_.in(snapshot); }

	void describe(ContextDescriptor& context) override;
	std::unique_ptr<OverlayControl> createOverlay(ImageEffect& effect, OverlayParameters& parameters) override;

private:
	TransformParametersOptions options_;
	Double2DParam translate_;
	DoubleParam rotate_;
	Double2DParam scale_;
	BooleanParam uniform_;
	Double2DParam skew_;
	Double2DParam center_;
};

OFXGRIP_NAMESPACE_END
