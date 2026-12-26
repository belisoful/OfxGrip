// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ManifestEffect.hpp
	@brief A manifest-based effect as the native layer sees it, with the event bus as a component.
*/
#pragma once

#include <ofxgrip/core/Events.hpp>
#include <ofxgrip/core/Extension.hpp>
#include <ofxgrip/ofx/components/Component.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>
#include <ofxgrip/ofx/features/About.hpp>
#include <ofxgrip/ofx/features/Debug.hpp>
#include <ofxgrip/ofx/features/InstanceTracker.hpp>
#include <ofxgrip/ofx/features/Licensing.hpp>
#include <ofxgrip/ofx/features/Localization.hpp>
#include <ofxgrip/ofx/features/Versioning.hpp>
#include <ofxgrip/ofx/features/Visibility.hpp>

#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

class Effect;
class OfxHostServices;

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
	EventBusComponent(Effect& effect, std::vector<ManifestFeature> features);

	int priority() const noexcept override { return kPriorityDefault; }
	/*! Loads the author's extensions first. The instance stays when a feature fails. */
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
	Error post(EventId id);
	/*! Posts an event and runs the features that have a place in it. Returns the first error of a
	    feature. */
	template <typename Run>
	Error deliver(Event& event, const Run& run);

	Effect& effect_;
	std::vector<ManifestFeature> features_;
	std::map<EventId, std::vector<std::pair<int, Component*>>> placed_;
};

std::unique_ptr<Versioning> manifestVersioning(Effect& effect);
std::unique_ptr<Visibility> manifestVisibility(Effect& effect);
std::unique_ptr<About> manifestAbout(Effect& effect);
std::unique_ptr<Debug> manifestDebug(Effect& effect);
std::unique_ptr<Licensing> manifestLicensing(OfxHostServices& services);
std::unique_ptr<InstanceTracker> manifestInstanceTracker(Effect& effect);
/*! Null without the property `internationalize` or a table in the bundle. */
std::unique_ptr<Localization> manifestLocalization(Effect& effect);
/*! The extension that localizes the `Api…` events of the instance. */
std::unique_ptr<Extension> localizedTraffic(const Localization& localization);

/*! Answers the native hooks with the hooks of an `Effect`. */
class ManifestEffect final : public ImageEffect {
public:
	explicit ManifestEffect(Effect& effect) : effect_(effect) {}
	Effect& effect() const noexcept { return effect_; }

	/*! The manifest describes the effect, so nothing calls these two. */
	void describe(EffectDescriptor&) override;
	void describeInContext(ContextDescriptor&) override;

	Error created() override;
	Error changed(const InstanceChangedArgs& change) override;
	void buildSnapshot(RenderSnapshotBuilder& builder) override;
	std::optional<RectD> regionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot) override;
	std::optional<ClipRegions> regionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot) override;
	std::optional<ClipFrames> framesNeeded(Time time, const RenderSnapshot& snapshot) override;
	std::optional<Identical> identity(const IsIdentityArgs& args, const RenderSnapshot& snapshot) override;
	std::optional<ClipPreferences> clipPreferences() override;
	Error sequenceBegan(const SequenceRenderArgs& args) override;
	Error sequenceEnded(const SequenceRenderArgs& args) override;
	Error render(RenderFrame& frame) override;

private:
	Error clicked(const ParameterSpec& spec, const InstanceChangedArgs& change);
	Effect& effect_;
};

/*! Makes the native side of an effect whose host services exist, with the event bus and `features`
    as its components. */
std::unique_ptr<ImageEffect> attachNativeEffect(Effect& effect, std::vector<ManifestFeature> features);

OFXGRIP_NAMESPACE_END
