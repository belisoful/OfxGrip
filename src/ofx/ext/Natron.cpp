// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/ext/Natron.hpp>

#include <algorithm>

OFXGRIP_NAMESPACE_BEGIN
namespace natron {

namespace {

bool hasCascading(const HostProfile& host)
{
	return host.capabilities.natron.cascadingChoices;
}

bool hasMasking(const HostProfile& host)
{
	return host.capabilities.natron.masking;
}

bool hasMixing(const HostProfile& host)
{
	return host.capabilities.natron.mixing;
}

bool hasSelector(const HostProfile& host)
{
	return host.capabilities.natron.channelSelector;
}

bool hasMarkdown(const HostProfile& host)
{
	return host.capabilities.natron.markdown;
}

bool hasOverlays(const HostProfile& host)
{
	return !host.capabilities.natron.nativeOverlays.empty();
}

/*! Takes the text up to `end` off the front, and `end` with it. The whole text without one. */
std::string_view taken(std::string_view& text, std::string_view end)
{
	const std::size_t at = text.find(end);
	const std::string_view part = text.substr(0, at);
	text.remove_prefix(at == std::string_view::npos ? text.size() : at + end.size());
	return part;
}

}  // namespace

bool available(const HostProfile& host) noexcept
{
	return host.capabilities.natron.present;
}

Error setOptions(ImageEffect& effect, const ParamHandle& choice, const std::vector<std::string>& options)
{
	if (!effect.host().profile().capabilities.natron.dynamicChoices) {
		return Error::make(ErrorCode::Unsupported, "The host keeps the options a choice was described with").with("parameter", choice.name);
	}
	const PropertySet properties = effect.params().properties(choice);
	if (Error e = properties.reset(kOfxParamPropChoiceOption)) {
		return e.with("parameter", choice.name);
	}
	return options.empty() ? Error::none() : properties.setStrings(kOfxParamPropChoiceOption, options);
}

ExtensionProperty cascading()
{
	return {kPropCascadingChoice, 1, &hasCascading};
}

std::string Plane::string() const
{
	std::string out = kPlaneNamePrefix + name;
	if (!label.empty()) {
		out += kPlaneLabelPart + label;
	}
	if (!channelsLabel.empty()) {
		out += kPlaneChannelsLabelPart + channelsLabel;
	}
	for (const std::string& channel : channels) {
		out += kPlaneChannelPart + channel;
	}
	return out;
}

std::optional<Plane> Plane::parse(std::string_view text)
{
	const std::string_view prefix = kPlaneNamePrefix;
	if (!text.starts_with(prefix)) {
		return std::nullopt;
	}
	text.remove_prefix(prefix.size());
	Plane plane;
	std::string_view head = taken(text, kPlaneChannelPart);
	if (head.find(kPlaneLabelPart) != std::string_view::npos) {
		plane.name = taken(head, kPlaneLabelPart);
		plane.label = taken(head, kPlaneChannelsLabelPart);
	} else {
		plane.name = taken(head, kPlaneChannelsLabelPart);
	}
	plane.channelsLabel = head;
	while (!text.empty()) {
		plane.channels.emplace_back(taken(text, kPlaneChannelPart));
	}
	return plane.name.empty() || plane.channels.empty() ? std::nullopt : std::optional(plane);
}

std::vector<std::string> extraPlanes(const ImageEffect& effect)
{
	return effect.host().properties().getStrings(kPropExtraPlanes);
}

void declareHostMasking(EffectDescriptor& effect)
{
	effect.extensionProperties.push_back({kPropHostMasking, 1, &hasMasking});
}

void declareHostMixing(EffectDescriptor& effect)
{
	effect.extensionProperties.push_back({kPropHostMixing, 1, &hasMixing});
}

void declareChannelSelector(EffectDescriptor& effect, Components components)
{
	effect.extensionProperties.push_back({kPropChannelSelector, std::string(ofxComponentsName(components)), &hasSelector});
}

void declareMarkdown(EffectDescriptor& effect)
{
	effect.extensionProperties.push_back({kPropDescriptionIsMarkdown, 1, &hasMarkdown});
}

bool drawsOverlay(const HostProfile& host, std::string_view type)
{
	const std::string start = std::string(kOverlayTypePart) + '_' + std::string(type) + '_';
	const std::vector<std::string>& drawn = host.capabilities.natron.nativeOverlays;
	return std::any_of(drawn.begin(), drawn.end(), [&](const std::string& overlay) { return overlay.starts_with(start); });
}

void declareOverlay(EffectDescriptor& effect, std::string_view type, const std::vector<std::string>& parameters)
{
	std::string text = std::string(kOverlayTypePart) + '_' + std::string(type);
	for (const std::string& parameter : parameters) {
		text += std::string("_") + kOverlayParameterPart + '_' + parameter;
	}
	// The property holds every overlay of the effect.
	for (ExtensionProperty& property : effect.extensionProperties) {
		if (property.name == kPropNativeOverlays) {
			std::get<std::vector<std::string>>(property.value).push_back(std::move(text));
			return;
		}
	}
	effect.extensionProperties.push_back({kPropNativeOverlays, std::vector<std::string>{std::move(text)}, &hasOverlays});
}

}  // namespace natron
OFXGRIP_NAMESPACE_END
