// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/archetypes/MultiPlaneEffect.hpp>

#include <ofxgrip/ofx/ext/Nuke.hpp>

#include <algorithm>

OFXGRIP_NAMESPACE_BEGIN

std::vector<std::string> MultiPlaneEffect::planes(const RenderSnapshot&, const std::vector<std::string>& present) const
{
	return present;
}

std::map<std::string, std::vector<std::string>> MultiPlaneEffect::planesRead(const RenderSnapshot&) const
{
	return {};
}

void MultiPlaneEffect::prepare(EffectDescriptor& effect)
{
	nuke::declarePlanes(effect);
}

void MultiPlaneEffect::prepareContext(ContextDescriptor& context)
{
	if (nuke::hasPlanes(context.host())) {
		const std::vector<Components> any{Components::RGBA, Components::RGB, Components::Alpha, Components::XY};
		context.clip(kClipSource).components(any);
		context.outputComponents(any);
	}
	context.add<nuke::Planes>([this](ImageEffect& effect, const RenderSnapshot& snapshot) {
		nuke::PlaneNeeds needs;
		needs.passThroughClip = kClipSource;
		for (const ClipDeclaration& clip : effect.clips()) {
			needs.clips[clip.name] = {nuke::kPlaneColour};
		}
		const std::vector<std::string> rendered = planes(snapshot, nuke::planes(effect.clip(kClipSource)));
		needs.clips[kClipOutput] = rendered;
		needs.clips[kClipSource] = rendered;
		for (const auto& [clip, names] : planesRead(snapshot)) {
			std::vector<std::string>& read = needs.clips[clip];
			for (const std::string& name : names) {
				if (std::find(read.begin(), read.end(), name) == read.end()) {
					read.push_back(name);
				}
			}
		}
		return needs;
	});
}

OFXGRIP_NAMESPACE_END
