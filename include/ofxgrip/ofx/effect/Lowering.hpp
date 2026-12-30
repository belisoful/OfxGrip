// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Lowering.hpp
	@brief Writes a native effect's descriptors to the host.

	Introduced in OfxGrip 0.5.0. A property the host refuses is recorded. The host rules of the
	quirks registry apply here, so an effect declares the same thing on every host.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/ofx/host/HostProfile.hpp>
#include <ofxgrip/ofx/api/Suites.hpp>
#include <ofxgrip/ofx/api/Properties.hpp>
#include <ofxgrip/ofx/effect/EffectDescriptor.hpp>

#include <optional>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! What the host did not take. */
struct DescribeReport {
	PropertyRejections rejected;
	std::vector<std::string> warnings;
	std::vector<std::string> omitted;  /*!< Parameters of a type the host lacks. */
};

/*! The type a host stores a parameter in, or nothing when it has none for it. An integer vector
    becomes a double vector where the host fails on integer ones (Q-RESOLVE-012). */
std::optional<ParamType> hostParamType(ParamType type, const HostProfile& host) noexcept;
/*! Whether a parameter animates on a host. */
bool paramAnimates(const ParamDeclaration& declaration, const HostProfile& host) noexcept;
/*! The depth a generator asks for on a host that would give it 8 bits (Q-RESOLVE-065): the deepest
    one that both support. Nothing on another host, and nothing for an effect that is also a filter
    or a transition, which follows its source. Introduced in OfxGrip 0.5.0. */
std::optional<BitDepth> generatedDepth(const EffectDescriptor& effect, const HostProfile& host);

Error lowerEffect(const EffectDescriptor& effect, bool temporalAccess, const HostProfile& host, const Suites& suites, OfxImageEffectHandle descriptor, OfxPluginEntryPoint* overlayEntry, DescribeReport& report);
/*! `label` names the page a host with pages gets when the effect declares none. */
Error lowerContext(const ContextDescriptor& context, const std::string& label, const Suites& suites, OfxImageEffectHandle descriptor, OfxCustomParamInterpFuncV1* customInterpolation, DescribeReport& report);

OFXGRIP_NAMESPACE_END
