// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  PreRender.hpp
	@brief The step before a render: the effect names the layers it reads and the output it yields.

	Introduced in OfxGrip 0.5.0. A layer that is not requested here is not available to the render.

	The hook runs once for the output's region, once for the regions and the frames a host asks about, and
	once for each render. It gives the same answers for the same `RenderInfo`. The step that asks for the
	output's region requests the whole layer.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/ClipInfo.hpp>
#include <ofxgrip/adapters/aegrip/Composition.hpp>
#include <ofxgrip/adapters/aegrip/EffectDescriptor.hpp>
#include <ofxgrip/adapters/aegrip/RenderSnapshot.hpp>
#include <ofxgrip/adapters/aegrip/HostProfile.hpp>

#include <memory>
#include <optional>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN
class RenderSnapshot;
OFXGRIP_NAMESPACE_END

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

class EffectDeclaration;

/*! What a pre-render needs from the host. The adapter implements it. */
class PreRenderHost {
public:
	virtual ~PreRenderHost() = default;
	virtual const HostProfile& profile() const noexcept = 0;
	/*! Reads a parameter's value at a time. */
	virtual Error read(const ParamSpec& spec, HostTime time, ParamValue& out) = 0;
	/*! Requests a layer. */
	virtual Result<LayerExtent> checkOut(const LayerCheckout& request) = 0;
	/*! The path of a path parameter at a time, in the render's pixels. The default has none. */
	virtual Result<PathData> readPath(const ParamSpec& spec, HostTime time)
	{
		(void)spec;
		(void)time;
		return PathData{};
	}
	/*! What OfxGrip's effect and its components read for this question, or null in a test without a host. */
	virtual const ofxgrip::RenderSnapshot* native() const noexcept { return nullptr; }
};

/*! The object `Effect::preRender` works with. */
class PreRender {
public:
	const RenderInfo& info() const noexcept { return snapshot_->info_; }
	/*! The part of the output the host wants. */
	const PixelRect& requested() const noexcept { return snapshot_->info_.requested; }
	const HostProfile& profile() const noexcept { return host_.profile(); }

	/*! A parameter's value at the frame's time. */
	template <typename Handle>
	decltype(auto) value(Handle handle) const
	{
		return std::as_const(*snapshot_).value(handle);
	}
	/*! A plain parameter's value at another time. The descriptor states `readsOtherTimes`. */
	template <typename Handle>
	typename Handle::ValueType valueAt(Handle handle, HostTime time)
	{
		using V = typename Handle::ValueType;
		const ParamValue found = read(handle.id, time);
		if constexpr (Handle::kType == ParamType::Arbitrary) {
			return *static_cast<const V*>(found.arbitrary.get());
		} else {
			return found.value.template as<V>();
		}
	}
	/*! The value by a disk ID, at the frame's time and at another one. */
	const ParamValue& valueOf(ParameterId id) const { return std::as_const(*snapshot_).valueOf(id); }
	ParamValue valueAt(ParameterId id, HostTime time) { return read(id, time); }
	/*! Gives the render another value than the host's. */
	Error replaceValue(ParameterId id, ParamValue value);
	/*! The path of a path parameter, as `RenderSnapshot::path` gives it. */
	const PathData& path(PathParam path) const { return snapshot_->path(path); }
	/*! The snapshot so far. */
	const RenderSnapshot& snapshot() const noexcept { return *snapshot_; }
	/*! OfxGrip's own snapshot, with what its components added. Null in a test without a host. Keep a copy of
	    what the render needs. */
	const ofxgrip::RenderSnapshot* native() const noexcept { return host_.native(); }
	/*! The key of the chosen popup entry. */
	const std::string& entry(PopupParam popup) const { return snapshot_->entry(popup); }
	/*! The author's sequence data. */
	template <FlatValue T>
	const T& instanceData() const
	{
		return snapshot_->template instanceData<T>();
	}

	/*! The composition's camera, lights, and background, and the clip the effect is on. OpenFX has no
	    composition and does not describe a clip, so each gives nothing. The descriptor states `readsCamera`,
	    `readsLights`, `mixesDependencies`, or `readsClip`, and a call without the statement throws, as it
	    does in AEGrip. */
	std::optional<CompositionCamera> camera(HostTime time) const;
	std::vector<CompositionLight> lights(HostTime time) const;
	std::optional<RGB> background() const;
	std::optional<ClipInfo> clip() const;

	/*! Requests the layer the effect is on, at the frame's time or another one. */
	LayerExtent request(LayerRequest name, const PixelRect& area) { return checkOut(name, kParameterIdRoot, area, info().time); }
	LayerExtent request(LayerRequest name, const PixelRect& area, HostTime time) { return checkOut(name, kParameterIdRoot, area, time); }
	/*! Requests the layer a parameter names. A parameter set to None gives an extent that is not
	    connected, and the render gets no pixels for it. */
	LayerExtent request(LayerRequest name, LayerParam layer, const PixelRect& area) { return checkOut(name, layer.id, area, info().time); }
	LayerExtent request(LayerRequest name, LayerParam layer, const PixelRect& area, HostTime time) { return checkOut(name, layer.id, area, time); }

	/*! States the output as what a requested layer yields, grown by some pixels. */
	void resultFrom(LayerRequest name, double grownBy = 0);
	/*! States the output. `result` is cut to the requested part. `largest` must not depend on what the
	    host requested, because it is the region of the output. */
	void setResult(const PixelRect& result, const PixelRect& largest);

	/*! Keeps a value for the render: what `preRender` worked out and the render needs again. One value
	    per type. */
	template <typename T>
	void keep(T value)
	{
		snapshot_->kept_[typeKey<T>()] = std::make_shared<const T>(std::move(value));
	}

	/*! Names what the picture depends on beside the parameters. The descriptor states `mixesDependencies`.
	    OpenFX has no such function: a host that cached a frame shows it until a parameter or an input
	    changes. `write` runs, so a mistake in it shows here too. */
	template <typename Write>
	void dependsOn(Write write)
	{
		requireDependencies();
		Bytes bytes;
		ByteWriter writer(bytes);
		write(writer);
	}

	/*! Reads the parameters, calls the effect's `preRender`, and checks its answers. The framework calls
	    this once per question of the host, on any thread. */
	static Result<std::shared_ptr<const RenderSnapshot>> run(const EffectDeclaration& declaration, const InstanceView& instance, const RenderInfo& info, PreRenderHost& host);

private:
	PreRender(const EffectDeclaration& declaration, const InstanceView& instance, const RenderInfo& info, PreRenderHost& host);
	friend class EffectDeclaration;
	Error readAll();
	void requireResult() const;
	ParamValue read(ParameterId id, HostTime time);
	LayerExtent checkOut(LayerRequest name, ParameterId layer, const PixelRect& area, HostTime time);
	void requireOtherTimes(HostTime time) const;
	void requireDependencies() const;

	const EffectDeclaration& declaration_;
	PreRenderHost& host_;
	std::shared_ptr<RenderSnapshot> snapshot_;
	bool hasResult_{false};
};

OFXGRIP_AEGRIP_NAMESPACE_END
