// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Natron.hpp
	@brief What Natron adds to OpenFX and to Nuke's extensions, for a native effect: options that
	       change on an instance, planes of any name, a mask and a mix the host applies, and handles
	       the host draws.

	Introduced in OfxGrip 0.5.0. Every call is safe on every host. `HostCapabilities::natron` holds
	what the host states. On another host a declaration has no effect and a question answers
	nothing. Natron also has planes, views, and transforms (`Nuke.hpp`).
*/
#pragma once

#include <ofxgrip/ofx/api/NatronExtensions.hpp>
#include <ofxgrip/ofx/effect/EffectDescriptor.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN
namespace natron {

/*! Whether the host is Natron, whatever name it states (Q-NATRON-001). */
bool available(const HostProfile& host) noexcept;

// ---- options ------------------------------------------------------------------------------------------

/*! Replaces the options of a choice on an instance. Fails with `Unsupported` on a host whose options
    stay as described (Q-NUKE-006). The value stays the index it was. An effect whose options follow a
    clip calls it from `created` and from `changed` for the clip (Q-NATRON-004). */
Error setOptions(ImageEffect& effect, const ParamHandle& choice, const std::vector<std::string>& options);
/*! Has a slash in an option start a submenu. For `ParamBuilder::extension`. */
ExtensionProperty cascading();

// ---- planes -------------------------------------------------------------------------------------------

/*! A plane with a name of its own. `string` is the name the plane has in every call. */
struct Plane {
	/*! The unique name, such as `com.example.depth`. */
	std::string name;
	std::string label;          /*!< Empty uses the name. */
	std::string channelsLabel;  /*!< What the channels are together, such as `Motion`. */
	/*! One to four. */
	std::vector<std::string> channels;

	std::string string() const;
	/*! Nothing for a name of another form, such as the color plane's. */
	static std::optional<Plane> parse(std::string_view text);
	bool operator==(const Plane&) const = default;
};
/*! The planes the user added to the effect's output. */
std::vector<std::string> extraPlanes(const ImageEffect& effect);

// ---- what the host does for the effect ------------------------------------------------------------------

/*! Has the host add a mask input, and apply it to the output. */
void declareHostMasking(EffectDescriptor& effect);
/*! Has the host add a mix control, and apply it to the output. */
void declareHostMixing(EffectDescriptor& effect);
/*! Which channels the host's switches start with: `RGBA`, `RGB`, `Alpha`, or `None` for no switches.
    A host with the switches adds them to every effect that does not declare `None`. `ChannelSelect`
    declares no parameters there. */
void declareChannelSelector(EffectDescriptor& effect, Components components);
/*! States that `EffectDescriptor::description` is Markdown. */
void declareMarkdown(EffectDescriptor& effect);

/*! Whether the host draws a kind of handle, such as `Point2D`, `Transform2D`, or `CornerPin2D`. */
bool drawsOverlay(const HostProfile& host, std::string_view type);
/*! Has the host draw handles for parameters, in the order the kind has them. A host that does not
    draw the kind leaves it to the effect's own overlay. */
void declareOverlay(EffectDescriptor& effect, std::string_view type, const std::vector<std::string>& parameters);

}  // namespace natron
OFXGRIP_NAMESPACE_END
