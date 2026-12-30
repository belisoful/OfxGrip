// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  EffectDescriptor.hpp
	@brief What an effect is and what it needs from the host, stated once.

	Introduced in OfxGrip 0.5.0. The author states intent, and the adapter turns it into OpenFX's
	descriptor. A few statements of AEGrip have no counterpart in OpenFX. Their comments say so, and the
	log names the ones an effect makes.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/InstanceState.hpp>
#include <ofxgrip/adapters/aegrip/Namespace.hpp>
#include <ofxgrip/core/FlatType.hpp>
#include <ofxgrip/ofx/effect/EffectDescriptor.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! The longest name After Effects stores, in bytes. The adapter keeps the limit, so a declaration fits
    both hosts. */
inline constexpr std::size_t kMaxNameBytes = 31;

/*! How finished a release is. OpenFX's version numbers do not state it. */
enum class ReleaseStage : std::uint8_t {
	Develop = 0,
	Alpha,
	Beta,
	Release,
};

/*! An effect's version. The limits are those of an Adobe host. */
struct EffectVersion {
	unsigned major{1};   /*!< Up to 127. */
	unsigned minor{0};   /*!< Up to 15. */
	unsigned bugfix{0};  /*!< Up to 15. */
	ReleaseStage stage{ReleaseStage::Release};
	unsigned build{1};   /*!< Up to 511. */
	bool operator==(const EffectVersion&) const = default;
};

/*! The highest bit depth an effect renders at. Each depth includes the ones below. These are the depths of
    After Effects, so an effect never gets half floats. */
enum class DeepestDepth : std::uint8_t {
	Eight = 0,
	Sixteen,
	Float,
};

class EffectFeature;

/*! The declaration an author fills in `Effect::setup`. */
struct EffectDescriptor {
	std::string name;       /*!< Shown in the host's menu. Up to 31 bytes. */
	/*! The identity an Adobe project stores. An OpenFX project stores the identifier that
	    `OFXGRIP_AEGRIP_EFFECT` names. */
	std::string matchName;
	std::string category;   /*!< The menu group. Up to 31 bytes. */
	EffectVersion version;
	std::string about;      /*!< The effect's description. */
	std::string supportUrl; /*!< Up to 255 bytes. */

	DeepestDepth depth{DeepestDepth::Float};
	/*! Frames render on several threads. An effect turns it off only for a library that cannot. */
	bool multiFrameRendering{true};
	/*! The effect reads a layer or a parameter at a time other than the one it renders. */
	bool readsOtherTimes{false};
	/*! The picture changes from frame to frame with the same parameters, as noise does. */
	bool variesOverTime{false};
	/*! The output can be larger than the layer. */
	bool expandsOutput{false};
	/*! Each output pixel depends only on the same input pixel. OpenFX has no use for it. */
	bool everyPixelIndependent{false};
	/*! The effect shows color that lies under zero alpha. A host that hands over premultiplied color has
	    none there. */
	bool readsTransparentPixels{false};
	/*! `PreRender::dependsOn` is used. No OpenFX host puts an effect's data into the key of a frame it
	    caches, so it does nothing. */
	bool mixesDependencies{false};
	/*! `Effect::updateParamsUI` is used. */
	bool updatesParameterUI{false};
	/*! `Effect::options` shows a dialog. The host shows an Options button. */
	bool optionsDialog{false};
	/*! The button's text. Empty shows "Options...". Up to 31 bytes. */
	std::string optionsName;
	/*! `Effect::render` handles a frame on the GPU, which a kernel does. It needs `DeepestDepth::Float`.
	    The host is offered each GPU for which every `FrameKernel` of the effect has a build. Without a
	    kernel, it is offered each GPU that `FrameStage.hpp` and `RenderFrame::copy` run on. */
	bool rendersOnGpu{false};
	/*! What else draws on a GPU, such as a feature. Each says whether it runs there, and the log gets the
	    reason for a no. */
	std::vector<std::function<bool(GpuApi api, LogService* log)>> gpuRenderers;
	/*! `Effect::createOverlay` makes a control over the layer. */
	bool drawsOverlay{false};
	/*! `PreRender::camera`, `PreRender::lights`, and `PreRender::clip` are used. OpenFX has no composition
	    and does not describe a clip, so each gives nothing. The statements keep a declaration good for both
	    hosts. */
	bool readsCamera{false};
	bool readsLights{false};
	bool readsClip{false};
	/*! `Effect::externalDependencies` names files or fonts the project needs. No OpenFX host asks. */
	bool externalDependencies{false};
	/*! `Effect::dynamicFlags` narrows what the descriptor states by the current parameters. OpenFX has a
	    counterpart for `variesOverTime` alone. */
	bool dynamicFlags{false};

	/*! Declares the type of the data each applied effect keeps. */
	template <FlatValue T>
	void sequenceData()
	{
		sequenceType = std::make_shared<FlatTypeOf<T>>();
	}
	std::shared_ptr<const FlatType> sequenceType;  /*!< Null when the effect keeps none. */

	/*! The keyed data a new effect starts with, for an effect that keeps `kInstanceState`. Nothing keeps
	    none. */
	std::optional<InstanceState> state;

	/*! Adds a part that works beside the effect, and gives it back. */
	template <typename F, typename... Arguments>
	F& add(Arguments&&... arguments)
	{
		auto feature = std::make_shared<F>(std::forward<Arguments>(arguments)...);
		features.push_back(feature);
		return *feature;
	}
	std::vector<std::shared_ptr<EffectFeature>> features;

	/*! Adds a component of OfxGrip, such as `MaskMix`. The arguments are copied, because each OpenFX
	    instance makes its own component. */
	template <typename T, typename... Arguments>
	void component(Arguments... arguments)
	{
		components.push_back([arguments...](ContextDescriptor& context) { static_cast<void>(context.add<T>(arguments...)); });
	}
	std::vector<std::function<void(ContextDescriptor&)>> components;
};

/*! Every problem of a descriptor. Empty when it is valid. */
std::vector<Error> checkDescriptor(const EffectDescriptor& descriptor);
/*! The problem of a name, or none. */
Error checkName(std::string_view what, std::string_view name);

OFXGRIP_AEGRIP_NAMESPACE_END
