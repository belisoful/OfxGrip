// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  MaskMix.hpp
	@brief The block that limits an effect to a mask and blends it with its source.

	Introduced in OfxGrip 0.5.0. The effect renders as if the block were absent. The block then blends
	the output with the source, by the `mix` parameter and the alpha of the mask clip.

	@code
	mask_ = &context.add<MaskMix>();
	@endcode

	A host can report every clip as connected (Q-RESOLVE-002). There the block adds an `Apply Mask`
	parameter, and a mask without an image counts as no mask.
*/
#pragma once

#include <ofxgrip/ofx/api/Names.hpp>
#include <ofxgrip/ofx/components/Component.hpp>
#include <ofxgrip/ofx/components/Priority.hpp>
#include <ofxgrip/ofx/effect/ParamDeclaration.hpp>

#include <string>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

struct InputImage;

struct MaskMixOptions {
	/*! The clip the output is blended with. In a context without it the blend is with transparent
	    black. */
	std::string source{kClipSource};
	/*! The mask clip the block declares. */
	std::string clip{"Mask"};
	bool mask{true};
	bool mix{true};
	std::string mixLabel{"Mix"};
	double mixDefault{1};
	/*! The group the parameters go in. */
	GroupParam parent{};
};

class MaskMix : public Component {
public:
	explicit MaskMix(MaskMixOptions options = {}) : options_(std::move(options)) {}

	/*! From 0, the source, to 1, the effect. */
	double mix(const RenderSnapshot& snapshot) const;
	bool inverted(const RenderSnapshot& snapshot) const;
	/*! What a render uses the mask for. */
	struct Mask {
		/*! Whether the effect is limited to the mask. */
		bool applies{false};
		/*! Null when the mask applies and has no image at this frame. It then covers nothing. */
		const InputImage* image{nullptr};
	};
	Mask mask(ImageEffect& effect, const RenderFrame& frame) const;

	int priority() const noexcept override { return kPriorityMaskMix; }
	void describe(ContextDescriptor& context) override;
	bool rendersOn(GpuApi api) const override;
	/*! Adds the source's region while the output shows the source. */
	void regionOfDefinition(ImageEffect& effect, const RegionArgs& args, const RenderSnapshot& snapshot, std::optional<RectD>& answer) override;
	/*! Adds the rendered region to the one the effect reads of the source, and sets the mask's. */
	void regionsOfInterest(ImageEffect& effect, const RegionArgs& args, const RenderSnapshot& snapshot, std::optional<ClipRegions>& answer) override;
	/*! The source at a mix of 0. An identity of the effect with another image holds only while the
	    output shows nothing of the source. */
	void identity(ImageEffect& effect, const IsIdentityArgs& args, const RenderSnapshot& snapshot, std::optional<Identical>& answer) override;
	bool changesRender(ImageEffect& effect, const RenderSnapshot& snapshot) override;
	Error rendered(ImageEffect& effect, RenderFrame& frame) override;

private:
	bool mayMask(const ImageEffect& effect, const RenderSnapshot& snapshot) const;
	MaskMixOptions options_;
	bool alwaysConnected_{false};
	bool hasSource_{false};
	DoubleParam mix_;
	BooleanParam invert_;
	BooleanParam apply_;
};

OFXGRIP_NAMESPACE_END
