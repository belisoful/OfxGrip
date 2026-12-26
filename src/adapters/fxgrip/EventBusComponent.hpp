// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  EventBusComponent.hpp
	@brief The event bus of a manifest-based effect as a component of the native layer.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Events.hpp>
#include <ofxgrip/ofx/components/Component.hpp>

#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

class Effect;

/*! The event of a host's change to a parameter or a clip. The parameter is `kParameterIdNone` for a
    clip, and for a parameter no manifest record describes. */
ChangeEvent manifestChange(Effect& effect, EventId id, const InstanceChangedArgs& change);

/*! A feature of a manifest-based effect, and its place among the observers of each event it acts
    on. A hook without a place here never runs. */
struct ManifestFeature {
	std::unique_ptr<Component> component;
	std::map<EventId, int> places;  /*!< The priority per event. It runs before the observers there. */
};

/*! Posts each action of an instance on the effect's event bus, and runs the features between the
    observers. An observer's veto of an answer is thrown, and one of a change or a flush is returned.
    A veto keeps the event from the observers after it, and stops no feature. */
class EventBusComponent final : public Component {
public:
	explicit EventBusComponent(Effect& effect) : effect_(effect) {}
	~EventBusComponent() override;

	int priority() const noexcept override { return kPriorityDefault; }
	/*! Attaches the effect to its host, makes the features, and loads the author's extensions. The
	    instance stays when a feature fails. */
	Error created(ImageEffect& effect) override;
	/*! Runs in reverse, features and observers. */
	void destroyed(ImageEffect& effect) noexcept override;
	Error changesBegan(ImageEffect&) override;
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override;
	Error changesEnded(ImageEffect&) override;
	Error flush(ImageEffect& effect) override;
	Error syncPrivateData(ImageEffect& effect) override;
	void purgeCaches(ImageEffect&) override;
	void buildSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder) override;
	void regionOfDefinition(ImageEffect&, const RegionArgs& args, const RenderSnapshot& snapshot, std::optional<RectD>& answer) override;
	void regionsOfInterest(ImageEffect&, const RegionArgs& args, const RenderSnapshot& snapshot, std::optional<ClipRegions>& answer) override;
	void framesNeeded(ImageEffect&, Time time, const RenderSnapshot& snapshot, std::optional<ClipFrames>& answer) override;
	void identity(ImageEffect&, const IsIdentityArgs& args, const RenderSnapshot& snapshot, std::optional<Identical>& answer) override;
	void clipPreferences(ImageEffect&, std::optional<ClipPreferences>& answer) override;
	void sequenceBegan(ImageEffect&, const SequenceRenderArgs& args) override;
	void sequenceEnded(ImageEffect&, const SequenceRenderArgs& args) override;
	Error rendered(ImageEffect&, RenderFrame& frame) override;

private:
	void place(std::vector<ManifestFeature> features);
	Error post(EventId id);
	/*! Posts an event and runs the features that have a place in it. Returns the first error of a
	    feature. */
	template <typename Run>
	Error deliver(Event& event, const Run& run);

	Effect& effect_;
	bool attached_{false};
	std::vector<ManifestFeature> features_;
	std::map<EventId, std::vector<std::pair<int, Component*>>> placed_;
};

OFXGRIP_FXGRIP_NAMESPACE_END
