// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/components/GeneratorExtent.hpp>

#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <algorithm>

OFXGRIP_NAMESPACE_BEGIN

GeneratorExtent::Mode GeneratorExtent::mode(const RenderSnapshot& snapshot) const
{
	return mode_.in(snapshot) == static_cast<int>(Mode::Rectangle) ? Mode::Rectangle : Mode::Project;
}

RectD GeneratorExtent::region(const RenderSnapshot& snapshot) const
{
	if (mode(snapshot) == Mode::Project) {
		const RenderInfo& info = snapshot.info();
		return {info.projectOffset.x, info.projectOffset.y, info.projectOffset.x + info.projectSize.x, info.projectOffset.y + info.projectSize.y};
	}
	const Point2D a = lowerLeft_.in(snapshot);
	const Point2D b = upperRight_.in(snapshot);
	return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
}

void GeneratorExtent::describe(ContextDescriptor& context)
{
	ParamSetDescriptor& params = context.params();
	mode_ = params.addChoice("extent").label("Extent").hint("The size of the generated image").option("Project").option("Rectangle").defaultIndex(0).animates(false).parent(options_.parent);
	const auto corner = [&](const char* name, const char* label, Point2D fraction) {
		return params.addDouble2D(name).label(label).doubleType(DoubleType::XYAbsolute).defaultCoordinates(CoordinateSystem::Normalised).defaultValue(fraction).parent(options_.parent).handle();
	};
	lowerLeft_ = corner("extentLowerLeft", "Lower Left", {0, 0});
	upperRight_ = corner("extentUpperRight", "Upper Right", {1, 1});
}

Error GeneratorExtent::showCorners(ImageEffect& effect) const
{
	const bool on = effect.params().get(mode_) == static_cast<int>(Mode::Rectangle);
	if (Error e = effect.params().setEnabled(lowerLeft_, on)) {
		return e;
	}
	return effect.params().setEnabled(upperRight_, on);
}

Error GeneratorExtent::created(ImageEffect& effect)
{
	return showCorners(effect);
}

Error GeneratorExtent::changed(ImageEffect& effect, const InstanceChangedArgs& change)
{
	return !change.isClip && change.name == mode_.name ? showCorners(effect) : Error::none();
}

void GeneratorExtent::regionOfDefinition(ImageEffect&, const RegionArgs&, const RenderSnapshot& snapshot, std::optional<RectD>& answer)
{
	if (!answer) {
		answer = region(snapshot);
	}
}

OFXGRIP_NAMESPACE_END
