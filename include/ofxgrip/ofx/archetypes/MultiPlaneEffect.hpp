// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  MultiPlaneEffect.hpp
	@brief The base of an effect that renders more than the color of its input, such as motion,
	       disparity, or depth.

	Introduced in OfxGrip 0.5.0. `filter` runs once for each plane the host asks for, and
	`frame.plane` names it. The frame's output and inputs are images of that plane. A plane has one to
	four channels. On a host without planes `filter` runs for the color.
*/
#pragma once

#include <ofxgrip/ofx/archetypes/FilterEffect.hpp>

#include <map>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

class MultiPlaneEffect : public FilterEffect {
public:
	/*! The planes to render, given the ones the source has. The default is all of them. The host
	    copies the others from the source. A name the source lacks makes a new plane. */
	virtual std::vector<std::string> planes(const RenderSnapshot& snapshot, const std::vector<std::string>& present) const;
	/*! The planes a render reads through `RenderFrame::inputPlane`, by clip. */
	virtual std::map<std::string, std::vector<std::string>> planesRead(const RenderSnapshot& snapshot) const;

protected:
	void prepare(EffectDescriptor& effect) override;
	void prepareContext(ContextDescriptor& context) override;
};

OFXGRIP_NAMESPACE_END
