// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ManifestEffect.hpp
	@brief A manifest-based effect as the native layer sees it, with the event bus as a component.
*/
#pragma once

#include <ofxgrip/core/Events.hpp>
#include <ofxgrip/ofx/components/Component.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>
#include <ofxgrip/ofx/features/Versioning.hpp>

#include <memory>
#include <optional>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

class Effect;

/*! Posts each action of an instance on the effect's event bus. An observer's veto of an answer is
    thrown, and one of a change or a flush is returned.
    @discussion The observers of `CreateInstance` that come before the native features get it from an
    `EventBusOpening`, and this component posts it to the others. */
class EventBusComponent final : public Component {
public:
	explicit EventBusComponent(Effect& effect) : effect_(effect) {}

	int priority() const noexcept override { return kPriorityDefault; }
	/*! Loads the author's extensions and posts `CreateInstance` to the observers before the native
	    features. A veto keeps the event from the observers after them, and stops no feature. */
	void openCreation();
	Error created(ImageEffect&) override;
	void destroyed(ImageEffect&) noexcept override;
	Error changesBegan(ImageEffect&) override;
	Error changed(ImageEffect&, const InstanceChangedArgs& change) override;
	Error changesEnded(ImageEffect&) override;
	Error flush(ImageEffect&) override;
	Error syncPrivateData(ImageEffect&) override;
	void purgeCaches(ImageEffect&) override;
	void buildSnapshot(ImageEffect&, RenderSnapshotBuilder& builder) override;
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
	Effect& effect_;
	PlainEvent creation_{EventId::CreateInstance};
};

/*! Runs `EventBusComponent::openCreation` before every other component. */
class EventBusOpening final : public Component {
public:
	explicit EventBusOpening(EventBusComponent& bus) : bus_(bus) {}
	int priority() const noexcept override { return kPriorityFirst - 1; }
	Error created(ImageEffect&) override;

private:
	EventBusComponent& bus_;
};

/*! The versioning feature over a manifest's parameters. */
class ManifestVersioning final : public Versioning {
public:
	explicit ManifestVersioning(Effect& effect);

protected:
	bool hasParameter(ImageEffect&, const std::string& name) const override;
	Error rename(ImageEffect&, const std::string& from, const std::string& to) override;

private:
	Effect& effect_;
};

/*! Answers the native hooks with the hooks of an `Effect`. */
class ManifestEffect final : public ImageEffect {
public:
	explicit ManifestEffect(Effect& effect) : effect_(effect) {}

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
std::unique_ptr<ImageEffect> attachNativeEffect(Effect& effect, std::vector<std::unique_ptr<Component>> features);

OFXGRIP_NAMESPACE_END
