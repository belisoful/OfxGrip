// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  RenderSnapshot.hpp
	@brief Everything a render reads apart from pixels, fixed before it starts (D-002).

	Introduced in OfxGrip 0.5.0. The framework reads every parameter at the frame's time, `preRender` adds
	what the effect needs beyond that, and the render receives the result as a constant. OpenFX asks for
	the regions, the frames, and the pixels in separate actions, so the adapter builds one for each.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/HostTime.hpp>
#include <ofxgrip/adapters/aegrip/Instance.hpp>
#include <ofxgrip/adapters/aegrip/Parameters.hpp>
#include <ofxgrip/adapters/aegrip/PixelRect.hpp>
#include <ofxgrip/core/Digest.hpp>
#include <ofxgrip/core/Path.hpp>
#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>

#include <map>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! What the host asks for. */
struct RenderInfo {
	HostTime time;
	Rational frameRate{24, 1};
	/*! How long the effect is. */
	HostTime duration;
	/*! The part of the output the host wants. */
	PixelRect requested;
	/*! The layer's size in the pixels of this render. */
	int layerWidth{0};
	int layerHeight{0};
	/*! The size of this render against full resolution: 0.5 at half. */
	Point2D downsample{1, 1};
	double pixelAspect{1};
	Field field{Field::None};
	BitDepth depth{BitDepth::UInt8};
	bool draft{false};
	bool gpu{false};

	/*! The frame that contains the time. */
	std::int64_t frame() const noexcept { return time.frameIndex(frameRate); }
	PixelRect layerRect() const noexcept { return {0, 0, layerWidth, layerHeight}; }
};

/*! An author's name for a layer it reads, from 1. The render finds the pixels by it. */
struct LayerRequest {
	int number{0};
	auto operator<=>(const LayerRequest&) const = default;
};

/*! What the host answered to a request. */
struct LayerExtent {
	PixelRect available;     /*!< The part of the request that holds pixels. */
	PixelRect largest;       /*!< All the pixels the layer has. */
	bool connected{false};   /*!< False for a layer parameter set to None. */
};

/*! A layer request and its answer. */
struct LayerCheckout {
	LayerRequest request;
	ParameterId layer{kParameterIdRoot};  /*!< `kParameterIdRoot` for the layer the effect is on. */
	HostTime time;
	PixelRect area;
	LayerExtent extent;
};

/*! The snapshot. */
class RenderSnapshot {
public:
	const RenderInfo& info() const noexcept { return info_; }
	/*! The instance's identifier. */
	const std::string& instanceId() const noexcept { return instanceId_; }

	/*! A parameter's value at the frame's time. An arbitrary value lives as long as the snapshot. */
	template <typename Handle>
	decltype(auto) value(Handle handle) const
	{
		using V = typename Handle::ValueType;
		static_assert(!std::is_void_v<V>, "this parameter type has no value");
		if constexpr (Handle::kType == ParamType::Arbitrary) {
			return *static_cast<const V*>(arbitrary(handle.id, typeKey<V>()));
		} else {
			return static_cast<V>(plain(handle.id).template as<V>());
		}
	}
	/*! The key of the chosen popup entry. */
	const std::string& entry(PopupParam popup) const;

	/*! A parameter's value by its disk ID, for code that works on any declaration. */
	const ParamValue& valueOf(ParameterId id) const;
	const ParamTable& table() const noexcept { return *params_; }

	/*! The path the user drew in the viewer for a path parameter, at the frame's time and in this render's
	    pixels, y down. A tangent is relative to its vertex. OpenFX has no masks a user could choose instead. */
	const PathData& path(PathParam path) const;

	/*! The author's sequence data as it was at pre-render. */
	template <FlatValue T>
	const T& instanceData() const
	{
		return *static_cast<const T*>(sequence(typeKey<T>()));
	}
	/*! What `PreRender::keep` stored. */
	template <typename T>
	const T& kept() const
	{
		return *static_cast<const T*>(keptValue(typeKey<T>()));
	}
	/*! What `PreRender::keep` stored, or null when it stored nothing of this type. */
	template <typename T>
	const T* findKept() const noexcept
	{
		const auto found = kept_.find(typeKey<T>());
		return found == kept_.end() ? nullptr : static_cast<const T*>(found->second.get());
	}

	const std::vector<LayerCheckout>& layers() const noexcept { return layers_; }
	/*! A layer's request, or null for one `preRender` did not make. */
	const LayerCheckout* layer(LayerRequest request) const noexcept;

	/*! The output this render yields, inside the requested part. */
	const PixelRect& result() const noexcept { return result_; }
	/*! The output the effect could yield at most. */
	const PixelRect& largestResult() const noexcept { return largest_; }

	/*! A digest of the values of some parameters, as the key of a cached result. The time is
	    not part of it, so two frames with equal values share a result. */
	template <typename... Handles>
	Sha256Digest digestOf(Handles... handles) const
	{
		return digest({handles.id...});
	}

private:
	friend class PreRender;
	const Value& plain(ParameterId id) const;
	const void* arbitrary(ParameterId id, TypeKey key) const;
	const void* sequence(TypeKey key) const;
	const void* keptValue(TypeKey key) const;
	Sha256Digest digest(std::initializer_list<ParameterId> ids) const;

	RenderInfo info_;
	const ParamTable* params_{nullptr};
	std::map<ParameterId, ParamValue> values_;
	std::map<ParameterId, PathData> paths_;
	std::string instanceId_;
	std::shared_ptr<const FlatType> sequenceType_;
	std::shared_ptr<const void> sequence_;
	std::map<TypeKey, std::shared_ptr<const void>> kept_;
	std::vector<LayerCheckout> layers_;
	PixelRect result_;
	PixelRect largest_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
