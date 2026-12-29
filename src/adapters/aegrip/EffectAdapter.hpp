// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  EffectAdapter.hpp
	@brief The native OpenFX effect that runs an AEGrip effect.

	OpenFX asks for the output's region, the regions of the inputs, the frames, and the pixels in separate
	actions. Each runs the effect's `preRender`, and `render` follows the last one.
*/
#pragma once

#include "AppliedComponents.hpp"
#include "ParameterMap.hpp"

#include <ofxgrip/adapters/aegrip/Effect.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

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

	/*! Restores or makes the instance's data. It runs before the components start, which may read it. */
	Error startInstance();
	/*! Puts the instance's data into the state the host saves. */
	Error saveInstance();

	/*! What the features' components reach. The parameters are there once the instance has started. */
	const EffectDeclaration& declaration() const noexcept { return *declaration_; }
	ParamHost& paramHost() noexcept;
	/*! Runs work with the parameters and the instance's data while the host reports a change. */
	void edit(ParameterId id, Time time, const std::function<void(ParamChange& change)>& work);
	/*! The identifier of the applied effect. */
	const std::string& instanceId() const { return data_->id(); }
	/*! The same for another thread, with the identifiers the effect had before. */
	std::shared_ptr<const InstanceIds> ids() const noexcept { return ids_; }
	/*! Reads and writes a value at one of the host's frames. A write there sets a keyframe. */
	Error readFrame(const ParamSpec& spec, Time frame, ParamValue& out);
	Error writeKeyframe(const ParamSpec& spec, Time frame, const ParamValue& value);
	/*! The frames of the parameter's keyframes. */
	std::vector<Time> keyframes(const ParamSpec& spec);

private:
	class Live;
	class Question;
	using Extents = std::function<LayerExtent(const LayerCheckout& checkout)>;

	/*! Groups the applied effects of this kind in OfxGrip's registry of instances. */
	std::string trackerKey() const { return "aegrip." + declaration_->descriptor().matchName; }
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
	/*! Whether the picture changes with the time alone, by the current parameters. */
	bool variesOverTime();
	/*! Whether the output can pass the layer's edge. */
	bool expands() const;
	Error writeOldProjectValues();
	void updateAppearance();
	/*! Gives the instance an identifier of its own at the user's first change, and tells the effect. */
	void takeOwnId();
	/*! A parameter's value as the effect takes it. The log states a popup's index without an entry. */
	ParamValue fromHost(const ParamSpec& spec, const Value& value, const LayerGrid& grid) const;
	/*! Hands the instance's data to the renders that start from now on. */
	void publish();

	const std::shared_ptr<const EffectDeclaration> declaration_;
	ParameterMap map_;
	std::unique_ptr<Live> live_;
	std::optional<aegrip::Instance> data_;  /*!< The main thread's. */
	const std::shared_ptr<InstanceIds> ids_{std::make_shared<InstanceIds>()};
	bool stored_{false};                    /*!< The host gave the instance's data back. */
	Bytes saved_;
	mutable std::mutex publishedMutex_;
	InstanceView published_;
	std::string lookProblem_;  /*!< Why the last update of the parameters' look failed. */
};

OFXGRIP_AEGRIP_NAMESPACE_END
