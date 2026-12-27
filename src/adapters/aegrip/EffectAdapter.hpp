// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  EffectAdapter.hpp
	@brief The native OpenFX effect that runs an AEGrip effect.

	OpenFX asks for the output's region, the regions of the inputs, the frames, and the pixels in separate
	actions. Each runs the effect's `preRender`, and `render` follows the last one.
*/
#pragma once

#include "ParameterMap.hpp"

#include <ofxgrip/adapters/aegrip/Effect.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

class EffectAdapter final : public ImageEffect {
public:
	explicit EffectAdapter(std::shared_ptr<const EffectDeclaration> declaration);
	~EffectAdapter() override;

	void describe(ofxgrip::EffectDescriptor& effect) override;
	void describeInContext(ContextDescriptor& context) override;

	Error created() override;
	void destroyed() noexcept override;
	Error changed(const InstanceChangedArgs& change) override;

	std::optional<RectD> regionOfDefinition(const RegionArgs& args, const ofxgrip::RenderSnapshot& snapshot) override;
	std::optional<ClipRegions> regionsOfInterest(const RegionArgs& args, const ofxgrip::RenderSnapshot& snapshot) override;
	std::optional<ClipFrames> framesNeeded(Time time, const ofxgrip::RenderSnapshot& snapshot) override;
	std::optional<ClipPreferences> clipPreferences() override;
	Error render(ofxgrip::RenderFrame& frame) override;

	std::string interpolateCustom(const ParamDeclaration& param, const std::string& left, const std::string& right, double amount, Time time) override;
	std::unique_ptr<OverlayControl> createOverlay(OverlayParameters& parameters) override;

	/*! Puts the instance's data into the state the host saves. */
	Error saveInstance();

private:
	class Live;
	class Question;
	using Extents = std::function<LayerExtent(const LayerCheckout& checkout)>;

	/*! The clip of a layer request. A layer parameter without an image can stand for the layer the effect
	    is on. */
	std::string clipOf(const LayerCheckout& checkout, const std::function<bool(const std::string&)>& hasImage) const;
	RectD layerAt(Time time) const;
	/*! What the clips state, for the actions without images. */
	Extents statedExtents(const LayerGrid& grid, const RenderInfo& info, Time time) const;
	LayerGrid gridAt(Time time, Point2D scale) const;
	RenderInfo infoOf(const ofxgrip::RenderInfo& host, const LayerGrid& grid) const;
	/*! Runs `preRender`. Throws what fails. */
	std::shared_ptr<const RenderSnapshot> ask(const ofxgrip::RenderSnapshot& snapshot, const LayerGrid& grid, const RenderInfo& info, const Extents& extents);
	/*! Whether the output can pass the layer's edge. */
	bool expands() const;
	Error writeOldProjectValues();
	void updateAppearance();
	/*! Hands the instance's data to the renders that start from now on. */
	void publish();

	const std::shared_ptr<const EffectDeclaration> declaration_;
	ParameterMap map_;
	std::unique_ptr<Live> live_;
	std::optional<aegrip::Instance> data_;  /*!< The main thread's. */
	Bytes saved_;
	mutable std::mutex publishedMutex_;
	InstanceView published_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
