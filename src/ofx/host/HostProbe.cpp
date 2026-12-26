// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/host/HostProbe.hpp>

#include <ofxgrip/ofx/api/NatronExtensions.hpp>
#include <ofxgrip/ofx/api/NukeExtensions.hpp>
#include <ofxgrip/ofx/api/PropertySet.hpp>

#include "ofxColour.h"
#include "ofxGPURender.h"
#include "ofxImageEffect.h"
#include "ofxParam.h"

#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

HostProfile probeHost(const Suites& suites)
{
	HostProfile profile;
	PropertySet hostProps(suites.property, suites.host->host);
	profile.hostName = hostProps.getString(kOfxPropName, std::string("unknown"), 0);
	profile.hostLabel = hostProps.getString(kOfxPropLabel, std::string(), 0);
	const std::vector<int> version = hostProps.getInts(kOfxPropVersion);
	profile.hostVersion = Version{version.size() > 0 ? static_cast<unsigned>(version[0]) : 0u, version.size() > 1 ? static_cast<unsigned>(version[1]) : 0u,
	                               version.size() > 2 ? static_cast<unsigned>(version[2]) : 0u};
	profile.hostVersionLabel = hostProps.getString(kOfxPropVersionLabel, std::string(), 0);
	const std::vector<int> api = hostProps.getInts(kOfxPropAPIVersion);
	profile.apiVersionMajor = api.size() > 0 ? api[0] : 1;
	profile.apiVersionMinor = api.size() > 1 ? api[1] : 0;
	profile.suites = suites.availability();
	HostCapabilities& c = profile.capabilities;
	c.supportsTiles = hostProps.getInt(kOfxImageEffectPropSupportsTiles, 1, 0) != 0;
	c.supportsMultiResolution = hostProps.getInt(kOfxImageEffectPropSupportsMultiResolution, 1, 0) != 0;
	c.supportsMultipleClipDepths = hostProps.getInt(kOfxImageEffectPropSupportsMultipleClipDepths, 0, 0) != 0;
	c.supportsMultipleClipPARs = hostProps.getInt(kOfxImageEffectPropSupportsMultipleClipPARs, 0, 0) != 0;
	c.supportsOverlays = hostProps.getInt(kOfxImageEffectPropSupportsOverlays, 1, 0) != 0;
	c.supportsCustomInteract = hostProps.getInt(kOfxParamHostPropSupportsCustomInteract, 0, 0) != 0;
	c.supportsChoiceAnimation = hostProps.getInt(kOfxParamHostPropSupportsChoiceAnimation, 0, 0) != 0;
	c.supportsBooleanAnimation = hostProps.getInt(kOfxParamHostPropSupportsBooleanAnimation, 0, 0) != 0;
	c.supportsStringAnimation = hostProps.getInt(kOfxParamHostPropSupportsStringAnimation, 0, 0) != 0;
	c.supportsCustomAnimation = hostProps.getInt(kOfxParamHostPropSupportsCustomAnimation, 0, 0) != 0;
	c.supportsStrChoice = hostProps.getInt(kOfxParamHostPropSupportsStrChoice, 0, 0) != 0;
	c.supportsStrChoiceAnimation = hostProps.getInt(kOfxParamHostPropSupportsStrChoiceAnimation, 0, 0) != 0;
	c.supportsParametricAnimation = hostProps.getInt(kOfxParamHostPropSupportsParametricAnimation, 0, 0) != 0;
	c.supportsSetableFrameRate = hostProps.getInt(kOfxImageEffectPropSetableFrameRate, 0, 0) != 0;
	c.supportsSetableFielding = hostProps.getInt(kOfxImageEffectPropSetableFielding, 0, 0) != 0;
	c.supportsRenderQualityDraft = hostProps.getInt(kOfxImageEffectPropRenderQualityDraft, 0, 0) != 0;
	c.temporalClipAccess = hostProps.getInt(kOfxImageEffectPropTemporalClipAccess, 0, 0) != 0;
	c.isBackground = hostProps.getInt(kOfxImageEffectHostPropIsBackground, 0, 0) != 0;
	c.maxParameters = hostProps.getInt(kOfxParamHostPropMaxParameters, -1, 0);
	c.maxPages = hostProps.getInt(kOfxParamHostPropMaxPages, 0, 0);
	c.metalRender = hostProps.getString(kOfxImageEffectPropMetalRenderSupported, std::string("false"), 0) == "true";
	c.cudaRender = hostProps.getString(kOfxImageEffectPropCudaRenderSupported, std::string("false"), 0) == "true";
	c.cudaStream = hostProps.getString(kOfxImageEffectPropCudaStreamSupported, std::string("false"), 0) == "true";
	c.openCLRender = hostProps.getString(kOfxImageEffectPropOpenCLRenderSupported, std::string("false"), 0) == "true";
	c.openGLRender = hostProps.getString(kOfxImageEffectPropOpenGLRenderSupported, std::string("false"), 0) == "true";
	c.nativeOrigin = hostProps.getString(kOfxImageEffectHostPropNativeOrigin, std::string(), 0);
	const std::string colourStyle = hostProps.getString(kOfxImageEffectPropColourManagementStyle, std::string(kOfxImageEffectColourManagementNone), 0);
	c.colourManagement = !colourStyle.empty() && colourStyle != kOfxImageEffectColourManagementNone;
	c.multiPlanar = hostProps.getInt(nuke::kPropMultiPlanar, 0, 0) != 0;
	c.canTransform = hostProps.getInt(nuke::kPropCanTransform, 0, 0) != 0;
	NatronCapabilities& n = c.natron;
	n.present = hostProps.getInt(natron::kPropIsNatron, 0, 0) != 0;
	n.dynamicChoices = hostProps.getInt(natron::kPropDynamicChoices, 0, 0) != 0;
	n.cascadingChoices = hostProps.getInt(natron::kPropCascadingChoice, 0, 0) != 0;
	n.masking = hostProps.getInt(natron::kPropHostMasking, 0, 0) != 0;
	n.mixing = hostProps.getInt(natron::kPropHostMixing, 0, 0) != 0;
	n.markdown = hostProps.getInt(natron::kPropDescriptionIsMarkdown, 0, 0) != 0;
	n.channelSelector = hostProps.getString(natron::kPropChannelSelector, std::string(kOfxImageComponentNone), 0) == kOfxImageComponentRGBA;
	n.nativeOverlays = hostProps.getStrings(natron::kPropNativeOverlays);
	c.supportedContexts = hostProps.getStrings(kOfxImageEffectPropSupportedContexts);
	c.supportedComponents = hostProps.getStrings(kOfxImageEffectPropSupportedComponents);
	c.supportedPixelDepths = hostProps.getStrings(kOfxImageEffectPropSupportedPixelDepths);
	profile.deriveIdentity();
	return profile;
}

OFXGRIP_NAMESPACE_END
