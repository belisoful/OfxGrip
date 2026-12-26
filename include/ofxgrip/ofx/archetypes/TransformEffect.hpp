// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  TransformEffect.hpp
	@brief The base of an effect that moves, turns, or bends the plane of its input.

	Introduced in OfxGrip 0.5.0. A subclass gives a matrix. The base answers the regions and the
	identity from it, and draws the image. The color is filtered as the host stores it, so a
	premultiplied clip has clean edges.
*/
#pragma once

#include <ofxgrip/core/Transform2D.hpp>
#include <ofxgrip/gpu/ResampleStage.hpp>
#include <ofxgrip/ofx/archetypes/FilterEffect.hpp>

OFXGRIP_NAMESPACE_BEGIN

class TransformEffect : public FilterEffect {
public:
	std::optional<RectD> regionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot) override;
	std::optional<ClipRegions> regionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot) override;
	std::optional<Identical> identity(const IsIdentityArgs& args, const RenderSnapshot& snapshot) override;

	/*! From a point of the source to where it goes, in canonical coordinates. */
	virtual Transform2D transform(const RenderSnapshot& snapshot) const = 0;
	/*! The default is the `filter` parameter, which `declareFilter` adds. */
	virtual ResampleFilter resampleFilter(const RenderSnapshot& snapshot) const;

protected:
	/*! Adds the `filter` choice. A subclass calls it from `declare`, in the place the choice has
	    among its parameters. Without it the filter is cubic. */
	void declareFilter(ContextDescriptor& context, const GroupParam& parent = {});
	Error filter(RenderFrame& frame, const InputImage& source) override;

private:
	ChoiceParam filter_;
};

OFXGRIP_NAMESPACE_END
