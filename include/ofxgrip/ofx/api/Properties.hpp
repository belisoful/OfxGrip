// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Properties.hpp
	@brief Typed property keys, grouped by the OpenFX object that owns them, and the property set
	       that takes only its owner's keys.

	Introduced in OfxGrip 0.5.0. A key fixes the name and the value type of a property, so a wrong
	type or a clip property on an effect does not compile. `Properties::raw` takes any name.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/ofx/api/PropertySet.hpp>

#include "ofxColour.h"
#include "ofxGPURender.h"
#include "ofxImageEffect.h"
#include "ofxParam.h"
#include "ofxParametricParam.h"

#include <optional>
#include <string>
#include <type_traits>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The owners. A descriptor and its instance share one, because most keys are on both. */
struct HostOwner {};
struct EffectOwner {};
struct ClipOwner {};
struct ImageOwner {};
struct ParamOwner {};
struct ParamSetOwner {};

/*! A property's name and type. `T` is `int`, `bool`, `double`, `std::string`, `void*`, or a vector
    of `int`, `double`, or `std::string`. OpenFX stores a `bool` as an int. */
template <typename Owner, typename T>
struct PropertyKey {
	const char* name;
};

/*! A property whose value is the string `"true"` or `"false"`. */
template <typename Owner>
struct FlagKey {
	const char* name;
};

/*! The writes a host refused while an effect was described. */
struct PropertyRejections {
	std::vector<std::string> names;
};

template <typename Owner>
class Properties {
public:
	Properties() = default;
	explicit Properties(PropertySet set) : set_(set) {}
	const PropertySet& raw() const noexcept { return set_; }
	bool valid() const noexcept { return set_.valid(); }

	template <typename T>
	bool has(PropertyKey<Owner, T> key) const { return set_.has(key.name); }

	/*! The value, or nothing when the host lacks the property. */
	template <typename T>
	std::optional<T> get(PropertyKey<Owner, T> key) const
	{
		if constexpr (std::is_same_v<T, bool>) {
			const std::optional<int> v = set_.getInt(key.name);
			return v ? std::optional<bool>(*v != 0) : std::nullopt;
		} else if constexpr (std::is_same_v<T, int>) {
			return set_.getInt(key.name);
		} else if constexpr (std::is_same_v<T, double>) {
			return set_.getDouble(key.name);
		} else if constexpr (std::is_same_v<T, std::string>) {
			return set_.getString(key.name);
		} else if constexpr (std::is_same_v<T, void*>) {
			return set_.getPointer(key.name);
		} else {
			if (!set_.has(key.name)) {
				return std::nullopt;
			}
			if constexpr (std::is_same_v<T, std::vector<int>>) {
				return set_.getInts(key.name);
			} else if constexpr (std::is_same_v<T, std::vector<double>>) {
				return set_.getDoubles(key.name);
			} else {
				return set_.getStrings(key.name);
			}
		}
	}
	template <typename T>
	T get(PropertyKey<Owner, T> key, T fallback) const { return get(key).value_or(std::move(fallback)); }
	std::optional<bool> get(FlagKey<Owner> key) const
	{
		const std::optional<std::string> v = set_.getString(key.name);
		return v ? std::optional<bool>(*v == "true") : std::nullopt;
	}

	template <typename T>
	Error set(PropertyKey<Owner, T> key, const std::type_identity_t<T>& value) const
	{
		if constexpr (std::is_same_v<T, bool>) {
			return set_.setInt(key.name, value ? 1 : 0);
		} else if constexpr (std::is_same_v<T, int>) {
			return set_.setInt(key.name, value);
		} else if constexpr (std::is_same_v<T, double>) {
			return set_.setDouble(key.name, value);
		} else if constexpr (std::is_same_v<T, std::string>) {
			return set_.setString(key.name, value);
		} else if constexpr (std::is_same_v<T, void*>) {
			return set_.setPointer(key.name, value);
		} else if constexpr (std::is_same_v<T, std::vector<int>>) {
			return set_.setInts(key.name, value);
		} else if constexpr (std::is_same_v<T, std::vector<double>>) {
			return set_.setDoubles(key.name, value);
		} else {
			return set_.setStrings(key.name, value);
		}
	}
	Error set(FlagKey<Owner> key, bool value) const { return set_.setString(key.name, value ? "true" : "false"); }

	/*! A write the host may refuse. A refusal is recorded. */
	template <typename Key, typename T>
	bool trySet(Key key, const T& value, PropertyRejections& rejections) const
	{
		if (set(key, value)) {
			rejections.names.emplace_back(key.name);
			return false;
		}
		return true;
	}

private:
	PropertySet set_;
};

namespace prop {

/*! The host description. */
namespace host {
inline constexpr PropertyKey<HostOwner, std::string> kName{kOfxPropName};
inline constexpr PropertyKey<HostOwner, std::string> kLabel{kOfxPropLabel};
inline constexpr PropertyKey<HostOwner, std::vector<int>> kVersion{kOfxPropVersion};
inline constexpr PropertyKey<HostOwner, std::vector<int>> kApiVersion{kOfxPropAPIVersion};
inline constexpr PropertyKey<HostOwner, std::vector<std::string>> kContexts{kOfxImageEffectPropSupportedContexts};
}  // namespace host

/*! The effect descriptor and instance. */
namespace effect {
inline constexpr PropertyKey<EffectOwner, std::string> kLabel{kOfxPropLabel};
inline constexpr PropertyKey<EffectOwner, std::string> kShortLabel{kOfxPropShortLabel};
inline constexpr PropertyKey<EffectOwner, std::string> kLongLabel{kOfxPropLongLabel};
inline constexpr PropertyKey<EffectOwner, std::string> kGrouping{kOfxImageEffectPluginPropGrouping};
inline constexpr PropertyKey<EffectOwner, std::string> kDescription{kOfxPropPluginDescription};
inline constexpr PropertyKey<EffectOwner, std::string> kFilePath{kOfxPluginPropFilePath};
inline constexpr PropertyKey<EffectOwner, std::string> kContext{kOfxImageEffectPropContext};
inline constexpr PropertyKey<EffectOwner, std::vector<std::string>> kContexts{kOfxImageEffectPropSupportedContexts};
inline constexpr PropertyKey<EffectOwner, std::vector<std::string>> kPixelDepths{kOfxImageEffectPropSupportedPixelDepths};
inline constexpr PropertyKey<EffectOwner, std::string> kThreadSafety{kOfxImageEffectPluginRenderThreadSafety};
inline constexpr PropertyKey<EffectOwner, bool> kHostFrameThreading{kOfxImageEffectPluginPropHostFrameThreading};
inline constexpr PropertyKey<EffectOwner, bool> kSingleInstance{kOfxImageEffectPluginPropSingleInstance};
inline constexpr PropertyKey<EffectOwner, bool> kMultiResolution{kOfxImageEffectPropSupportsMultiResolution};
inline constexpr PropertyKey<EffectOwner, bool> kTiles{kOfxImageEffectPropSupportsTiles};
inline constexpr PropertyKey<EffectOwner, bool> kTemporalClipAccess{kOfxImageEffectPropTemporalClipAccess};
inline constexpr PropertyKey<EffectOwner, std::vector<std::string>> kClipPreferencesParams{kOfxImageEffectPropClipPreferencesSlaveParam};
inline constexpr PropertyKey<EffectOwner, bool> kMultipleClipDepths{kOfxImageEffectPropSupportsMultipleClipDepths};
inline constexpr PropertyKey<EffectOwner, bool> kMultipleClipPixelAspects{kOfxImageEffectPropSupportsMultipleClipPARs};
inline constexpr PropertyKey<EffectOwner, bool> kFieldRenderTwiceAlways{kOfxImageEffectPluginPropFieldRenderTwiceAlways};
inline constexpr PropertyKey<EffectOwner, int> kSequentialRender{kOfxImageEffectInstancePropSequentialRender};
inline constexpr FlagKey<EffectOwner> kCpuRender{kOfxImageEffectPropCPURenderSupported};
inline constexpr FlagKey<EffectOwner> kOpenGLRender{kOfxImageEffectPropOpenGLRenderSupported};
inline constexpr FlagKey<EffectOwner> kMetalRender{kOfxImageEffectPropMetalRenderSupported};
inline constexpr FlagKey<EffectOwner> kCudaRender{kOfxImageEffectPropCudaRenderSupported};
inline constexpr FlagKey<EffectOwner> kCudaStream{kOfxImageEffectPropCudaStreamSupported};
inline constexpr FlagKey<EffectOwner> kOpenCLRender{kOfxImageEffectPropOpenCLRenderSupported};
inline constexpr PropertyKey<EffectOwner, std::string> kColourManagementStyle{kOfxImageEffectPropColourManagementStyle};
inline constexpr PropertyKey<EffectOwner, std::vector<std::string>> kColourManagementConfigs{kOfxImageEffectPropColourManagementAvailableConfigs};
inline constexpr PropertyKey<EffectOwner, void*> kInstanceData{kOfxPropInstanceData};
inline constexpr PropertyKey<EffectOwner, double> kFrameRate{kOfxImageEffectPropFrameRate};
inline constexpr PropertyKey<EffectOwner, std::vector<double>> kProjectSize{kOfxImageEffectPropProjectSize};
inline constexpr PropertyKey<EffectOwner, std::vector<double>> kProjectOffset{kOfxImageEffectPropProjectOffset};
inline constexpr PropertyKey<EffectOwner, std::vector<double>> kProjectExtent{kOfxImageEffectPropProjectExtent};
inline constexpr PropertyKey<EffectOwner, double> kProjectPixelAspect{kOfxImageEffectPropProjectPixelAspectRatio};
inline constexpr PropertyKey<EffectOwner, double> kDuration{kOfxImageEffectInstancePropEffectDuration};
}  // namespace effect

/*! The clip descriptor and instance. */
namespace clip {
inline constexpr PropertyKey<ClipOwner, std::string> kLabel{kOfxPropLabel};
inline constexpr PropertyKey<ClipOwner, std::vector<std::string>> kSupportedComponents{kOfxImageEffectPropSupportedComponents};
inline constexpr PropertyKey<ClipOwner, bool> kOptional{kOfxImageClipPropOptional};
inline constexpr PropertyKey<ClipOwner, bool> kMask{kOfxImageClipPropIsMask};
inline constexpr PropertyKey<ClipOwner, bool> kTemporalAccess{kOfxImageEffectPropTemporalClipAccess};
inline constexpr PropertyKey<ClipOwner, bool> kTiles{kOfxImageEffectPropSupportsTiles};
inline constexpr PropertyKey<ClipOwner, std::string> kFieldExtraction{kOfxImageClipPropFieldExtraction};
inline constexpr PropertyKey<ClipOwner, bool> kConnected{kOfxImageClipPropConnected};
inline constexpr PropertyKey<ClipOwner, std::string> kComponents{kOfxImageEffectPropComponents};
inline constexpr PropertyKey<ClipOwner, std::string> kPixelDepth{kOfxImageEffectPropPixelDepth};
inline constexpr PropertyKey<ClipOwner, std::string> kUnmappedComponents{kOfxImageClipPropUnmappedComponents};
inline constexpr PropertyKey<ClipOwner, std::string> kUnmappedPixelDepth{kOfxImageClipPropUnmappedPixelDepth};
inline constexpr PropertyKey<ClipOwner, std::string> kPremultiplication{kOfxImageEffectPropPreMultiplication};
inline constexpr PropertyKey<ClipOwner, double> kPixelAspect{kOfxImagePropPixelAspectRatio};
inline constexpr PropertyKey<ClipOwner, std::string> kFieldOrder{kOfxImageClipPropFieldOrder};
inline constexpr PropertyKey<ClipOwner, bool> kContinuousSamples{kOfxImageClipPropContinuousSamples};
inline constexpr PropertyKey<ClipOwner, std::string> kColourspace{kOfxImageClipPropColourspace};
}  // namespace clip

/*! An image. */
namespace image {
inline constexpr PropertyKey<ImageOwner, void*> kData{kOfxImagePropData};
inline constexpr PropertyKey<ImageOwner, int> kRowBytes{kOfxImagePropRowBytes};
inline constexpr PropertyKey<ImageOwner, std::vector<int>> kBounds{kOfxImagePropBounds};
inline constexpr PropertyKey<ImageOwner, std::vector<int>> kRegionOfDefinition{kOfxImagePropRegionOfDefinition};
inline constexpr PropertyKey<ImageOwner, std::string> kUniqueIdentifier{kOfxImagePropUniqueIdentifier};
}  // namespace image

/*! A parameter descriptor and instance. The type of the default and the ranges depends on the
    parameter's type, so those have no key. */
namespace param {
inline constexpr PropertyKey<ParamOwner, std::string> kLabel{kOfxPropLabel};
inline constexpr PropertyKey<ParamOwner, std::string> kHint{kOfxParamPropHint};
inline constexpr PropertyKey<ParamOwner, std::string> kScriptName{kOfxParamPropScriptName};
inline constexpr PropertyKey<ParamOwner, std::string> kParent{kOfxParamPropParent};
inline constexpr PropertyKey<ParamOwner, bool> kSecret{kOfxParamPropSecret};
inline constexpr PropertyKey<ParamOwner, bool> kEnabled{kOfxParamPropEnabled};
inline constexpr PropertyKey<ParamOwner, bool> kAnimates{kOfxParamPropAnimates};
inline constexpr PropertyKey<ParamOwner, bool> kPersistent{kOfxParamPropPersistant};
inline constexpr PropertyKey<ParamOwner, bool> kEvaluateOnChange{kOfxParamPropEvaluateOnChange};
inline constexpr PropertyKey<ParamOwner, bool> kCanUndo{kOfxParamPropCanUndo};
inline constexpr PropertyKey<ParamOwner, bool> kPluginMayWrite{kOfxParamPropPluginMayWrite};
inline constexpr PropertyKey<ParamOwner, std::string> kCacheInvalidation{kOfxParamPropCacheInvalidation};
inline constexpr PropertyKey<ParamOwner, std::string> kDoubleType{kOfxParamPropDoubleType};
inline constexpr PropertyKey<ParamOwner, std::string> kDefaultCoordinateSystem{kOfxParamPropDefaultCoordinateSystem};
inline constexpr PropertyKey<ParamOwner, std::vector<double>> kIncrement{kOfxParamPropIncrement};
inline constexpr PropertyKey<ParamOwner, int> kDigits{kOfxParamPropDigits};
inline constexpr PropertyKey<ParamOwner, std::vector<std::string>> kDimensionLabels{kOfxParamPropDimensionLabel};
inline constexpr PropertyKey<ParamOwner, bool> kShowTimeMarker{kOfxParamPropShowTimeMarker};
inline constexpr PropertyKey<ParamOwner, std::vector<std::string>> kChoiceOptions{kOfxParamPropChoiceOption};
inline constexpr PropertyKey<ParamOwner, std::vector<int>> kChoiceOrder{kOfxParamPropChoiceOrder};
inline constexpr PropertyKey<ParamOwner, std::vector<std::string>> kChoiceEnum{kOfxParamPropChoiceEnum};
inline constexpr PropertyKey<ParamOwner, std::string> kStringMode{kOfxParamPropStringMode};
inline constexpr PropertyKey<ParamOwner, bool> kStringFilePathExists{kOfxParamPropStringFilePathExists};
inline constexpr PropertyKey<ParamOwner, bool> kGroupOpen{kOfxParamPropGroupOpen};
inline constexpr PropertyKey<ParamOwner, std::vector<std::string>> kPageChildren{kOfxParamPropPageChild};
inline constexpr PropertyKey<ParamOwner, int> kParametricDimension{kOfxParamPropParametricDimension};
inline constexpr PropertyKey<ParamOwner, std::vector<double>> kParametricUIColour{kOfxParamPropParametricUIColour};
inline constexpr PropertyKey<ParamOwner, std::vector<double>> kParametricRange{kOfxParamPropParametricRange};
}  // namespace param

/*! A parameter set. */
namespace paramset {
inline constexpr PropertyKey<ParamSetOwner, bool> kNeedsSyncing{kOfxPropParamSetNeedsSyncing};
inline constexpr PropertyKey<ParamSetOwner, std::vector<std::string>> kPageOrder{kOfxPluginPropParamPageOrder};
}  // namespace paramset

}  // namespace prop

OFXGRIP_NAMESPACE_END
