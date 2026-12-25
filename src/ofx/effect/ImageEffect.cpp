// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include "EffectInstance.hpp"

#include <ofxgrip/core/CustomInterpolation.hpp>

OFXGRIP_NAMESPACE_BEGIN

ImageEffect::ImageEffect() = default;
ImageEffect::~ImageEffect() = default;

ImageEffect::Instance& ImageEffect::instance() const
{
	if (!instance_ || !instance_->params) {
		throw OfxGripException(Error::make(ErrorCode::WrongPhase, "The effect object is not an instance yet"));
	}
	return *instance_;
}

HostInstance& ImageEffect::host() const
{
	return instance().host;
}

ParamSet& ImageEffect::params() const
{
	return *instance().params;
}

EffectKind ImageEffect::context() const
{
	return instance().context;
}

ClipInstance ImageEffect::clip(std::string_view name) const
{
	return ClipInstance(instance().host, std::string(name));
}

const std::deque<ClipDeclaration>& ImageEffect::clips() const
{
	return instance().clips;
}

const std::string& ImageEffect::bundlePath() const
{
	return instance().bundlePath;
}

RenderSnapshot ImageEffect::snapshotAt(const RenderMoment& moment)
{
	Instance& self = instance();
	RenderInfo info = self.host.renderInfo(moment, self.context, self.clipNames);
	if (self.colourManagement && self.host.profile().capabilities.colourManagement) {
		info.colourspace = self.host.colourspace(self.clipNames);
	}
	RenderSnapshotBuilder builder;
	builder.setInfo(std::move(info));
	self.params->readInto(builder, moment.time);
	buildSnapshot(builder);
	for (const std::unique_ptr<Component>& component : self.components) {
		component->buildSnapshot(*this, builder);
	}
	return builder.build();
}

std::string ImageEffect::interpolateCustom(const ParamDeclaration& param, const std::string& left, const std::string& right, double amount, Time time)
{
	(void)param;
	(void)time;
	return interpolateCustomText(left, right, amount);
}

OFXGRIP_NAMESPACE_END
