// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/archetypes/TransformEffect.hpp>

#include <ofxgrip/ofx/effect/RenderStage.hpp>
#include <ofxgrip/ofx/ext/Nuke.hpp>

#include <algorithm>

OFXGRIP_NAMESPACE_BEGIN

namespace {

RectD grown(const RectD& r, double x, double y)
{
	return {r.x1 - x, r.y1 - y, r.x2 + x, r.y2 + y};
}

}  // namespace

void TransformEffect::prepare(EffectDescriptor& effect)
{
	nuke::declareTransforms(effect);
}

void TransformEffect::prepareContext(ContextDescriptor& context)
{
	context.add<nuke::Transforms>([this](ImageEffect&, const RenderSnapshot& snapshot) { return matrixOnly(snapshot) ? std::optional(transform(snapshot)) : std::nullopt; });
}

void TransformEffect::declareFilter(ContextDescriptor& context, const GroupParam& parent)
{
	filter_ = context.params().addChoice("filter").label("Filter").hint("How the moved image is read between its pixels").option("Nearest").option("Linear").option("Cubic").defaultIndex(static_cast<int>(ResampleFilter::Cubic)).parent(parent);
}

ResampleFilter TransformEffect::resampleFilter(const RenderSnapshot& snapshot) const
{
	const int cubic = static_cast<int>(ResampleFilter::Cubic);
	return static_cast<ResampleFilter>(std::clamp(filter_ ? filter_.in(snapshot, cubic) : cubic, 0, cubic));
}

std::optional<RectD> TransformEffect::regionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot)
{
	const std::optional<RectD> source = clip(kClipSource).regionOfDefinition(args.time);
	const Transform2D matrix = transform(snapshot);
	if (!source || matrix.isIdentity()) {
		return source;
	}
	// The filter spreads the edge. Where the plane has no bounded image the host's default stands.
	const double reach = resampleReach(resampleFilter(snapshot));
	return matrix.bounds(grown(*source, reach / args.renderScale.x, reach / args.renderScale.y));
}

std::optional<ClipRegions> TransformEffect::regionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot)
{
	const Transform2D matrix = transform(snapshot);
	if (matrix.isIdentity()) {
		return ClipRegions{{kClipSource, args.regionOfInterest}};
	}
	const std::optional<Transform2D> back = matrix.inverse();
	const std::optional<RectD> region = back ? back->bounds(args.regionOfInterest) : std::nullopt;
	if (!region) {
		const std::optional<RectD> source = clip(kClipSource).regionOfDefinition(args.time);
		return source ? std::optional<ClipRegions>(ClipRegions{{kClipSource, *source}}) : std::nullopt;
	}
	const double reach = resampleReach(resampleFilter(snapshot));
	return ClipRegions{{kClipSource, grown(*region, reach / args.renderScale.x, reach / args.renderScale.y)}};
}

std::optional<Identical> TransformEffect::identity(const IsIdentityArgs&, const RenderSnapshot& snapshot)
{
	return transform(snapshot).isIdentity() ? std::optional<Identical>(Identical{}) : std::nullopt;
}

Error TransformEffect::filter(RenderFrame& frame, const InputImage& source)
{
	const std::optional<Transform2D> back = transform(frame.snapshot).inverse();
	if (!back) {
		return clearOutput(frame);
	}
	const double aspect = stageOutput(frame).desc().pixelAspect;
	ResampleStage stage;
	stage.image = stageImage(&source);
	stage.sourceFromDestination = back->inScale({frame.args.renderScale.x / aspect, frame.args.renderScale.y});
	stage.filter = resampleFilter(frame.snapshot);
	return runRenderStage(frame, std::move(stage));
}

OFXGRIP_NAMESPACE_END
