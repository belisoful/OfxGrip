// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "InstanceActions.hpp"

#include "EffectInstance.hpp"

#include <ofxgrip/ofx/effect/RenderWatermark.hpp>
#include <ofxgrip/ofx/effect/FrameImages.hpp>
#include <ofxgrip/ofx/effect/Lowering.hpp>
#include <ofxgrip/ofx/effect/Replies.hpp>

#include <algorithm>
#include <cmath>
#include <deque>
#include <optional>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! Whether an image other than a mask is connected. */
bool hasSource(const ImageEffect& effect)
{
	const std::deque<ClipDeclaration>& clips = effect.clips();
	return std::any_of(clips.begin(), clips.end(), [&effect](const ClipDeclaration& clip) { return !clip.mask && effect.clip(clip.name).connected(); });
}

}  // namespace

ParamAccess& InstanceActions::paramAccess(ImageEffect& effect)
{
	return *effect.instance().access;
}

void InstanceActions::addToSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder)
{
	for (const std::unique_ptr<Component>& component : effect.instance().components) {
		component->buildSnapshot(effect, builder);
	}
}

OfxStatus InstanceActions::finish(const char* what, const Error& e)
{
	if (e && !e.isCancellation()) {
		log_.error(std::string(what) + " failed: " + e.describe());
	}
	return statusOf(e);
}

Error InstanceActions::create(ImageEffect& effect)
{
	ImageEffect::Instance& self = *effect.instance_;
	struct Rollback {
		ImageEffect& effect;
		std::size_t created{0};
		~Rollback()
		{
			while (created > 0) {
				effect.instance_->components[--created]->destroyed(effect);
			}
		}
	} rollback{effect};
	for (const std::unique_ptr<Component>& component : self.components) {
		if (Error e = component->created(effect); e && !e.isCancellation()) {
			return e;
		}
		++rollback.created;
	}
	if (Error e = effect.created(); e && !e.isCancellation()) {
		return e;
	}
	rollback.created = 0;
	// Q-RESOLVE-041: the size the instance starts with enters the state while writes are
	// allowed. The call stores it.
	self.host.canonicalScale();
	if (Error e = flush(effect)) {
		log_.warning("The instance state was not saved: " + e.describe());
	}
	return Error::none();
}

void InstanceActions::destroy(ImageEffect& effect) noexcept
{
	effect.destroyed();
	auto& components = effect.instance_->components;
	for (auto it = components.rbegin(); it != components.rend(); ++it) {
		(*it)->destroyed(effect);
	}
}

Error InstanceActions::flush(ImageEffect& effect)
{
	// The state is committed whatever fails.
	Error e;
	for (const std::unique_ptr<Component>& component : effect.instance_->components) {
		const Error failed = component->flush(effect);
		e = e ? e : failed;
	}
	const Error saved = effect.host().state().commit();
	return e ? e : saved;
}

OfxStatus InstanceActions::changed(ImageEffect& effect, InstanceChangedArgs change)
{
	const HostInstance::PhaseScope scope(Phase::InstanceChanged);
	effect.host().setChangeTime(change.time);
	change.renderScale = toEffectScale(change.renderScale, effect.host().canonicalScale());
	if (!change.isClip && change.reason != ChangeReason::TimeChanged) {
		// The dispatcher drops the reports of the plug-in's own writes, so this change is the host's.
		effect.instance_->params->forgetOutsideWrites(change.name);
	}
	Error e;
	for (const std::unique_ptr<Component>& component : effect.instance_->components) {
		if (!e) {
			e = component->changed(effect, change);
		}
	}
	if (!e) {
		e = effect.changed(change);
	}
	const Error saved = flush(effect);
	return finish("The change", e ? e : saved);
}

OfxStatus InstanceActions::sync(ImageEffect& effect)
{
	const HostInstance::PhaseScope scope(Phase::SyncPrivateData);
	// The host may not ask again before it saves, so the state is committed whatever fails.
	Error e;
	for (const std::unique_ptr<Component>& component : effect.instance_->components) {
		const Error failed = component->syncPrivateData(effect);
		e = e ? e : failed;
	}
	const Error failed = effect.syncPrivateData();
	e = e ? e : failed;
	// After the effect, whose own writes during the sync then stand.
	effect.instance_->params->repeatOutsideWrites();
	const Error saved = effect.host().state().commit();
	return finish("The sync", e ? e : saved);
}

OfxStatus InstanceActions::dispatch(Action action, ImageEffect& effect, const PropertySet& in, const PropertySet& out)
{
	using Scope = HostInstance::PhaseScope;
	switch (action) {
	case Action::BeginInstanceChanged:
	case Action::EndInstanceChanged: {
		if (effect.host().isWriting()) {
			// Q-RESOLVE-039: the bracket around the report of the plug-in's own write.
			return kOfxStatOK;
		}
		const Scope scope(Phase::InstanceChanged);
		const bool begins = action == Action::BeginInstanceChanged;
		Error e;
		for (const std::unique_ptr<Component>& component : effect.instance_->components) {
			if (!e) {
				e = begins ? component->changesBegan(effect) : component->changesEnded(effect);
			}
		}
		if (!e) {
			e = begins ? effect.changesBegan() : effect.changesEnded();
		}
		return finish("The change", e ? e : effect.host().state().commit());
	}
	case Action::BeginInstanceEdit:
		return finish("Opening the controls", effect.editBegan());
	case Action::EndInstanceEdit:
		return finish("Closing the controls", effect.editEnded());
	case Action::SyncPrivateData:
		return sync(effect);
	case Action::PurgeCaches:
		for (const std::unique_ptr<Component>& component : effect.instance_->components) {
			component->purgeCaches(effect);
		}
		effect.purgeCaches();
		return kOfxStatOK;
	case Action::GetRegionOfDefinition:
		return regionOfDefinition(effect, in, out);
	case Action::GetRegionsOfInterest:
		return regionsOfInterest(effect, in, out);
	case Action::GetTimeDomain: {
		const Scope scope(Phase::Geometry);
		const std::optional<FrameRange> range = effect.timeDomain();
		return range ? finish("The time domain", writeTimeDomain(*range, out)) : kOfxStatReplyDefault;
	}
	case Action::GetFramesNeeded:
		return framesNeeded(effect, in, out);
	case Action::GetClipPreferences: {
		const Scope scope(Phase::ClipPreferences);
		std::optional<ClipPreferences> answer = effect.clipPreferences();
		for (const std::unique_ptr<Component>& component : effect.instance_->components) {
			component->clipPreferences(effect, answer);
		}
		if (effect.instance_->frameVarying) {
			if (!answer) {
				answer.emplace();
			}
			answer->frameVarying = true;
		}
		// An effect with a source keeps the source's depth.
		if (const std::optional<BitDepth> depth = effect.instance_->generatedDepth; depth && !hasSource(effect)) {
			if (!answer) {
				answer.emplace();
			}
			answer->depths.emplace(kOfxImageEffectOutputClipName, *depth);
		}
		if (!answer) {
			return kOfxStatReplyDefault;
		}
		writeClipPreferences(*answer, out);
		return kOfxStatOK;
	}
	case Action::GetOutputColourspace: {
		const Scope scope(Phase::ClipPreferences);
		const std::optional<std::string> name = effect.outputColourspace(in.getStrings(kOfxImageClipPropPreferredColourspaces));
		return name ? finish("The output colourspace", writeOutputColourspace(*name, out)) : kOfxStatReplyDefault;
	}
	case Action::IsIdentity:
		return identity(effect, in, out);
	case Action::BeginSequenceRender:
	case Action::EndSequenceRender: {
		const Scope scope(Phase::Render);
		SequenceRenderArgs args = readSequenceRenderArgs(in);
		args.renderScale = toEffectScale(args.renderScale, effect.host().canonicalScale());
		const bool begins = action == Action::BeginSequenceRender;
		const Error e = begins ? effect.sequenceBegan(args) : effect.sequenceEnded(args);
		for (const std::unique_ptr<Component>& component : effect.instance_->components) {
			begins ? component->sequenceBegan(effect, args) : component->sequenceEnded(effect, args);
		}
		return finish("The sequence", e);
	}
	case Action::Render:
		return render(effect, in);
	case Action::OpenGLContextAttached:
	case Action::OpenGLContextDetached: {
		const Scope scope(Phase::Render);
		return finish("The OpenGL context", action == Action::OpenGLContextAttached ? effect.openGLAttached() : effect.openGLDetached());
	}
	default:
		return kOfxStatReplyDefault;
	}
}

OfxStatus InstanceActions::hostAction(const char* name, ImageEffect& effect, const PropertySet& in, const PropertySet& out)
{
	const HostInstance::PhaseScope scope(Phase::Geometry);
	for (const std::unique_ptr<Component>& component : effect.instance_->components) {
		if (const std::optional<Error> answer = component->hostAction(effect, name, in, out)) {
			return finish(name, *answer);
		}
	}
	return kOfxStatReplyDefault;
}

OfxStatus InstanceActions::regionOfDefinition(ImageEffect& effect, const PropertySet& in, const PropertySet& out)
{
	const HostInstance::PhaseScope scope(Phase::Geometry);
	RegionArgs args = readRegionArgs(in, false);
	const double k = effect.host().canonicalScale();
	args.renderScale = toEffectScale(args.renderScale, k);
	const RenderSnapshot snapshot = effect.snapshotAt({.time = args.time, .renderScale = args.renderScale});
	std::optional<RectD> answer = effect.regionOfDefinition(args, snapshot);
	for (const std::unique_ptr<Component>& component : effect.instance_->components) {
		component->regionOfDefinition(effect, args, snapshot, answer);
	}
	return answer ? finish("The region of definition", writeRegionOfDefinition(*answer, k, out)) : kOfxStatReplyDefault;
}

OfxStatus InstanceActions::regionsOfInterest(ImageEffect& effect, const PropertySet& in, const PropertySet& out)
{
	const HostInstance::PhaseScope scope(Phase::Geometry);
	RegionArgs args = readRegionArgs(in, true);
	const double k = effect.host().canonicalScale();
	args.renderScale = toEffectScale(args.renderScale, k);
	RectD& roi = args.regionOfInterest;
	roi = {roi.x1 * k, roi.y1 * k, roi.x2 * k, roi.y2 * k};
	const RenderSnapshot snapshot = effect.snapshotAt({.time = args.time, .renderScale = args.renderScale});
	std::optional<ClipRegions> answer = effect.regionsOfInterest(args, snapshot);
	for (const std::unique_ptr<Component>& component : effect.instance_->components) {
		component->regionsOfInterest(effect, args, snapshot, answer);
	}
	if (!answer) {
		return kOfxStatReplyDefault;
	}
	writeRegionsOfInterest(*answer, k, out);
	return kOfxStatOK;
}

OfxStatus InstanceActions::framesNeeded(ImageEffect& effect, const PropertySet& in, const PropertySet& out)
{
	const HostInstance::PhaseScope scope(Phase::Geometry);
	const Time time = in.getDouble(kOfxPropTime, 0.0, 0);
	const RenderSnapshot snapshot = effect.snapshotAt({.time = time, .renderScale = toEffectScale({1, 1}, effect.host().canonicalScale())});
	std::optional<ClipFrames> answer = effect.framesNeeded(time, snapshot);
	if (const std::optional<Time> source = snapshot.info().sourceTime; !answer && source) {
		// The host's default is the output time, which a retimer does not read.
		answer = ClipFrames{{kClipSource, {{std::floor(*source), std::ceil(*source)}}}};
	}
	for (const std::unique_ptr<Component>& component : effect.instance_->components) {
		component->framesNeeded(effect, time, snapshot, answer);
	}
	if (!answer) {
		return kOfxStatReplyDefault;
	}
	writeFramesNeeded(effect.host(), *answer, out);
	return kOfxStatOK;
}

OfxStatus InstanceActions::identity(ImageEffect& effect, const PropertySet& in, const PropertySet& out)
{
	const HostInstance::PhaseScope scope(Phase::Geometry);
	IsIdentityArgs args = readIsIdentityArgs(in);
	args.renderScale = toEffectScale(args.renderScale, effect.host().canonicalScale());
	const RenderSnapshot snapshot = effect.snapshotAt({.time = args.time, .renderScale = args.renderScale, .field = args.field, .window = args.renderWindow});
	std::optional<Identical> answer = effect.identity(args, snapshot);
	for (const std::unique_ptr<Component>& component : effect.instance_->components) {
		component->identity(effect, args, snapshot, answer);
	}
	if (!answer) {
		return kOfxStatReplyDefault;
	}
	// A retimer that passes its source through shows the frame the host names.
	const Time time = answer->time.value_or(snapshot.info().sourceTime.value_or(args.time));
	writeIdentity(answer->clip, time, effect.instance_->clipNames, out);
	return kOfxStatOK;
}

OfxStatus InstanceActions::render(ImageEffect& effect, const PropertySet& in)
{
	const HostInstance::PhaseScope scope(Phase::Render);
	HostInstance& host = effect.host();
	const EffectLock::Hold lock = host.effectLock().holdForRender();
	RenderArgs args = readRenderArgs(in);
	args.renderScale = toEffectScale(args.renderScale, host.canonicalScale());
	const RenderSnapshot snapshot = effect.snapshotAt({args.time, args.renderScale, args.field, args.renderWindow, args.draft, args.interactive, args.sequentialStatus, args.nukeView});

	if (!effect.instance_->multiPlanar || args.openGLEnabled) {
		return renderPlane(effect, snapshot, args, {});
	}
	if (args.nukePlanes.empty()) {
		return renderPlane(effect, snapshot, args, nuke::kPlaneColour);
	}
	for (const std::string& plane : args.nukePlanes) {
		if (const OfxStatus status = renderPlane(effect, snapshot, args, plane); status != kOfxStatOK) {
			return status;
		}
	}
	return kOfxStatOK;
}

OfxStatus InstanceActions::renderPlane(ImageEffect& effect, const RenderSnapshot& snapshot, const RenderArgs& args, const std::string& plane)
{
	HostInstance& host = effect.host();
	FrameImages images(host, args, plane);
	RenderFrame frame(snapshot, args, host.threading(), host.feedback());
	if (!plane.empty()) {
		frame.plane = plane;
	} else if (!args.nukePlanes.empty()) {
		// The host renders the planes of a single-plane effect one at a time.
		frame.plane = args.nukePlanes.front();
	}
	if (!args.openGLEnabled) {
		if (Error e = images.fetchOutput(frame, effect.instance_->depths)) {
			return finish("Render", e);
		}
		std::vector<FrameInput> inputs;
		for (const ClipDeclaration& clip : effect.clips()) {
			inputs.push_back({clip.name, clip.temporalAccess || effect.instance_->temporalAccess});
		}
		images.fetchInputs(frame, inputs);
		if (Error e = images.finishHostWork()) {
			return finish("Render", e);
		}
	}
	for (const std::unique_ptr<Component>& component : effect.instance_->components) {
		if (Error e = component->rendering(effect, frame)) {
			return finish("Render", e);
		}
	}
	if (Error e = effect.render(frame)) {
		return finish("Render", e);
	}
	for (const std::unique_ptr<Component>& component : effect.instance_->components) {
		if (Error e = component->rendered(effect, frame)) {
			return finish("Render", e);
		}
	}
	for (const std::unique_ptr<Component>& component : effect.instance_->components) {
		const std::optional<WatermarkConfiguration> mark = component->watermark(effect, snapshot);
		if (!mark) {
			continue;
		}
		if (args.openGLEnabled) {
			return finish("The watermark", Error::make(ErrorCode::Unsupported, "An OpenGL render has no output image to mark"));
		}
		if (Error e = applyRenderWatermark(frame, *mark)) {
			return finish("The watermark", e);
		}
	}
	return kOfxStatOK;
}

OFXGRIP_NAMESPACE_END
