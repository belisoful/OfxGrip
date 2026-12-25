// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/ext/Resolve.hpp>

OFXGRIP_NAMESPACE_BEGIN
namespace resolve {

bool available(const HostProfile& host) noexcept
{
	return host.has(Quirk::ResolveOfxExtensions);
}

void declareNoSpatialAwareness(EffectDescriptor& effect)
{
	effect.extensionProperties.emplace_back(kPropNoSpatialAwareness, "true");
}

void declarePlanarImages(EffectDescriptor& effect)
{
	effect.extensionProperties.emplace_back(kPropPlanarIOSupported, "true");
}

Page page(const ImageEffect& effect)
{
	const std::string& name = effect.host().resolvePage();
	if (name == kPageEdit) {
		return Page::Edit;
	}
	if (name == kPageColor) {
		return Page::Color;
	}
	return name == kPageFusion ? Page::Fusion : Page::None;
}

std::optional<std::string> sourceFilePath(const ImageEffect& effect)
{
	std::optional<std::string> path = effect.host().properties().getString(kPropSourceFilePath);
	return path && !path->empty() ? path : std::nullopt;
}

std::optional<int> sourceFrame(const RenderArgs& args) noexcept
{
	return args.resolveSourceFrame >= 0 ? std::optional<int>(args.resolveSourceFrame) : std::nullopt;
}

Eye eye(const RenderArgs& args) noexcept
{
	return args.resolveEye == 1 ? Eye::Right : Eye::MonoOrLeft;
}

bool planarImages(const RenderArgs& args) noexcept
{
	return args.resolvePlanar;
}

bool thumbnail(const ClipInstance& clip)
{
	return clip.properties().raw().getInt(kClipPropThumbnail, 0, 0) != 0;
}

}  // namespace resolve
OFXGRIP_NAMESPACE_END
