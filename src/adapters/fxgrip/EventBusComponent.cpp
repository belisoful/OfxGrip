// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "EventBusComponent.hpp"

#include <ofxgrip/adapters/fxgrip/Effect.hpp>

#include <algorithm>
#include <exception>
#include <string>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

void throwIf(const Error& e)
{
	if (e) {
		throw OfxGripException(e);
	}
}

}  // namespace

ChangeEvent manifestChange(Effect& effect, EventId id, const InstanceChangedArgs& change)
{
	const ParameterId parameter = change.isClip ? kParameterIdNone : effect.services().parameters().idForKey(change.name);
	ChangeEvent event(id, parameter, change.name, change.time, change.reason);
	event.renderScale = change.renderScale;
	return event;
}

void EventBusComponent::place(std::vector<ManifestFeature> features)
{
	features_ = std::move(features);
	for (const ManifestFeature& feature : features_) {
		for (const auto& [event, priority] : feature.places) {
			placed_[event].emplace_back(priority, feature.component.get());
		}
	}
	for (auto& [event, placed] : placed_) {
		std::stable_sort(placed.begin(), placed.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
	}
}

Error EventBusComponent::post(EventId id)
{
	PlainEvent event(id);
	return effect_.bus().post(event);
}

template <typename Run>
Error EventBusComponent::deliver(Event& event, const Run& run)
{
	Error failed;
	PriorityRange observers;
	const auto post = [&] {
		if (!event.vetoed()) {
			effect_.bus().post(event, false, observers);
		}
	};
	if (const auto placed = placed_.find(event.id); placed != placed_.end()) {
		for (const auto& [priority, component] : placed->second) {
			if (priority > observers.first) {
				observers.last = priority - 1;
				post();
			}
			const Error e = run(*component);
			failed = failed ? failed : e;
			observers.first = priority;
		}
	}
	observers.last = PriorityRange{}.last;
	post();
	return failed;
}

EventBusComponent::~EventBusComponent()
{
	if (attached_) {
		// After a creation that failed, the extensions still use the features.
		effect_.extensions().unloadAll();
	}
}

Error EventBusComponent::created(ImageEffect& effect)
{
	attached_ = true;
	place(effect_.attach());
	effect_.loadExtensions(effect_.extensions());
	PlainEvent event(EventId::CreateInstance);
	if (Error e = deliver(event, [&](Component& feature) { return feature.created(effect); })) {
		effect_.services().log().error("A feature did not start: " + e.describe());
	}
	return Error::none();
}

void EventBusComponent::destroyed(ImageEffect& effect) noexcept
{
	PlainEvent event(EventId::DestroyInstance);
	PriorityRange observers;
	const auto guarded = [this](const auto& work) {
		try {
			work();
		} catch (const std::exception& e) {
			effect_.services().log().error(std::string("An observer of the instance's end threw: ") + e.what());
		} catch (...) {
			effect_.services().log().error("An observer of the instance's end threw an unknown exception");
		}
	};
	const auto post = [&] {
		if (!event.vetoed()) {
			effect_.bus().post(event, true, observers);
		}
	};
	if (const auto placed = placed_.find(event.id); placed != placed_.end()) {
		for (auto feature = placed->second.rbegin(); feature != placed->second.rend(); ++feature) {
			observers.first = feature->first;
			if (observers.first <= observers.last) {
				guarded(post);
			}
			feature->second->destroyed(effect);
			observers.last = feature->first - 1;
		}
	}
	observers.first = PriorityRange{}.first;
	guarded(post);
	guarded([this] { effect_.extensions().unloadAll(); });
}

Error EventBusComponent::changesBegan(ImageEffect&)
{
	return post(EventId::BeginInstanceChanged);
}

Error EventBusComponent::changed(ImageEffect& effect, const InstanceChangedArgs& change)
{
	ChangeEvent event = manifestChange(effect_, EventId::InstanceChanged, change);
	if (!change.isClip && event.parameter == kParameterIdNone) {
		// The hidden family string of a font menu.
		return Error::none();
	}
	effect_.ofxServices().recordFontFamily(event.parameter);
	const Error failed = deliver(event, [&](Component& feature) { return feature.changed(effect, change); });
	return event.vetoed() ? event.error : failed;
}

Error EventBusComponent::changesEnded(ImageEffect&)
{
	return post(EventId::EndInstanceChanged);
}

Error EventBusComponent::flush(ImageEffect& effect)
{
	PlainEvent event(EventId::Flush);
	const Error failed = deliver(event, [&](Component& feature) { return feature.flush(effect); });
	return event.vetoed() ? event.error : failed;
}

Error EventBusComponent::syncPrivateData(ImageEffect& effect)
{
	PlainEvent event(EventId::SyncPrivateData);
	return deliver(event, [&](Component& feature) { return feature.syncPrivateData(effect); });
}

void EventBusComponent::purgeCaches(ImageEffect&)
{
	throwIf(post(EventId::PurgeCaches));
}

void EventBusComponent::buildSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder)
{
	SnapshotEvent event(builder);
	(void)deliver(event, [&](Component& feature) {
		feature.buildSnapshot(effect, builder);
		return Error::none();
	});
}

void EventBusComponent::regionOfDefinition(ImageEffect&, const RegionArgs& args, const RenderSnapshot&, std::optional<RectD>& answer)
{
	RegionEvent event(EventId::RegionOfDefinition, args.time, args.renderScale);
	event.handled = answer.has_value();
	event.regionOfDefinition = answer.value_or(RectD{});
	throwIf(effect_.bus().post(event));
	answer = event.handled ? std::optional<RectD>(event.regionOfDefinition) : std::nullopt;
}

void EventBusComponent::regionsOfInterest(ImageEffect&, const RegionArgs& args, const RenderSnapshot&, std::optional<ClipRegions>& answer)
{
	RegionEvent event(EventId::RegionsOfInterest, args.time, args.renderScale);
	event.regionOfInterest = args.regionOfInterest;
	event.handled = answer.has_value();
	event.regions = std::move(answer).value_or(ClipRegions{});
	throwIf(effect_.bus().post(event));
	answer = event.handled ? std::optional<ClipRegions>(std::move(event.regions)) : std::nullopt;
}

void EventBusComponent::framesNeeded(ImageEffect&, Time time, const RenderSnapshot&, std::optional<ClipFrames>& answer)
{
	FramesEvent event(time);
	event.handled = answer.has_value();
	event.frames = std::move(answer).value_or(ClipFrames{});
	throwIf(effect_.bus().post(event));
	answer = event.handled ? std::optional<ClipFrames>(std::move(event.frames)) : std::nullopt;
}

void EventBusComponent::identity(ImageEffect&, const IsIdentityArgs& args, const RenderSnapshot& snapshot, std::optional<Identical>& answer)
{
	IdentityEvent event(args.time, args.renderScale);
	event.sourceTime = snapshot.info().sourceTime.value_or(args.time);
	if (answer) {
		event.identity = true;
		event.clip = answer->clip;
		event.sourceTime = answer->time.value_or(event.sourceTime);
	}
	throwIf(effect_.bus().post(event));
	answer = event.identity ? std::optional<Identical>(Identical{event.clip, event.sourceTime}) : std::nullopt;
}

void EventBusComponent::clipPreferences(ImageEffect&, std::optional<ClipPreferences>& answer)
{
	ClipPreferences preferences = answer.value_or(ClipPreferences{});
	ClipPreferencesEvent event(preferences);
	event.handled = answer.has_value();
	throwIf(effect_.bus().post(event));
	answer = event.handled ? std::optional<ClipPreferences>(std::move(preferences)) : std::nullopt;
}

void EventBusComponent::sequenceBegan(ImageEffect&, const SequenceRenderArgs&)
{
	post(EventId::BeginSequenceRender);
}

void EventBusComponent::sequenceEnded(ImageEffect&, const SequenceRenderArgs&)
{
	post(EventId::EndSequenceRender);
}

Error EventBusComponent::rendered(ImageEffect&, RenderFrame&)
{
	post(EventId::Render);
	return Error::none();
}

OFXGRIP_FXGRIP_NAMESPACE_END
