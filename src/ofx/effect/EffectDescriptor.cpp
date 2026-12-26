// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/EffectDescriptor.hpp>

#include <ofxgrip/ofx/api/Names.hpp>
#include <ofxgrip/ofx/effect/Lowering.hpp>

#include <algorithm>

OFXGRIP_NAMESPACE_BEGIN

ContextDescriptor::ContextDescriptor(EffectKind context, const HostProfile& host, ParameterIds& ids, std::string bundlePath, DescribePurpose purpose)
: context_(context), purpose_(purpose), host_(host), bundlePath_(std::move(bundlePath)), params_(ids)
{
	switch (context) {
	case EffectKind::Filter:
		supply(kClipSource);
		break;
	case EffectKind::Transition:
		supply(kClipSourceFrom);
		supply(kClipSourceTo);
		break;
	case EffectKind::Retimer:
		supply(kClipSource).temporalAccess = true;
		break;
	case EffectKind::Paint:
		supply(kClipSource);
		supply(kClipBrush).components = {Components::Alpha};
		break;
	default:
		break;
	}
}

ClipDeclaration& ContextDescriptor::supply(const char* name)
{
	ClipDeclaration& clip = clips_.emplace_back();
	clip.name = name;
	return clip;
}

const ParamDeclaration* ContextDescriptor::described(std::string_view name) const noexcept
{
	if (described_ == nullptr) {
		return nullptr;
	}
	const auto found = std::find_if(described_->begin(), described_->end(), [name](const ParamDeclaration& p) { return p.name == name; });
	return found == described_->end() ? nullptr : &*found;
}

bool ContextDescriptor::supports(ParamType type) const noexcept
{
	return hostParamType(type, host_).has_value();
}

ClipBuilder ContextDescriptor::clip(std::string_view name)
{
	const auto it = std::find_if(clips_.begin(), clips_.end(), [&](const ClipDeclaration& c) { return c.name == name; });
	if (it != clips_.end()) {
		return ClipBuilder(*it);
	}
	params_.fail(Error::make(ErrorCode::InvalidParameter, "The context has no such clip").with("clip", std::string(name)));
	return ClipBuilder(rejected_.emplace_back());
}

ClipBuilder ContextDescriptor::addClip(std::string name)
{
	const bool taken = std::any_of(clips_.begin(), clips_.end(), [&](const ClipDeclaration& c) { return c.name == name; });
	if (name.empty() || name == kClipOutput || taken) {
		params_.fail(Error::make(ErrorCode::InvalidParameter, "A clip needs a name no other clip of the context has").with("clip", name));
		return ClipBuilder(rejected_.emplace_back());
	}
	ClipDeclaration& clip = clips_.emplace_back();
	clip.name = std::move(name);
	clip.optional = context_ != EffectKind::General;
	return ClipBuilder(clip);
}

void ContextDescriptor::orderClips(const std::vector<std::string>& names)
{
	const auto place = [&](const ClipDeclaration& clip) { return std::find(names.begin(), names.end(), clip.name) - names.begin(); };
	std::stable_sort(clips_.begin(), clips_.end(), [&](const ClipDeclaration& a, const ClipDeclaration& b) { return place(a) < place(b); });
}

NumericBuilder<double> ContextDescriptor::contextParameter()
{
	const char* name = requiredParameterName(context_);
	if (name == nullptr) {
		return {params_, params_.reject("", ParamType::Double, "The host controls no parameter in this context")};
	}
	if (params_.find(name) != nullptr) {
		return {params_, params_.reject(name, ParamType::Double, "Two parameters have the same name")};
	}
	ParamDeclaration& declaration = params_.declarations_.emplace_back();
	declaration.name = name;
	declaration.hostControlled = true;
	return {params_, declaration};
}

std::vector<std::string> ContextDescriptor::clipNames() const
{
	std::vector<std::string> names;
	for (const ClipDeclaration& clip : clips_) {
		names.push_back(clip.name);
	}
	return names;
}

void ContextDescriptor::prepareForHost()
{
	for (const std::unique_ptr<Component>& component : components_) {
		component->described(*this);
	}
}

Error ContextDescriptor::finish()
{
	const auto fail = [this](const char* message, const ClipDeclaration& clip) { params_.fail(Error::make(ErrorCode::InvalidParameter, message).with("clip", clip.name)); };
	for (const ClipDeclaration& clip : clips_) {
		const bool supplied = (clip.name == kClipSource && (context_ == EffectKind::Filter || context_ == EffectKind::Retimer || context_ == EffectKind::Paint)) || (clip.name == kClipBrush && context_ == EffectKind::Paint) || ((clip.name == kClipSourceFrom || clip.name == kClipSourceTo) && context_ == EffectKind::Transition);
		if (clip.components.empty()) {
			fail("A clip needs a component type", clip);
		}
		if (supplied && clip.optional) {
			fail("OpenFX requires this clip in the context", clip);
		}
		if (!supplied && !clip.optional && context_ != EffectKind::General) {
			fail("Only a general effect can require a clip of its own", clip);
		}
		if (context_ == EffectKind::Paint && clip.name == kClipBrush && clip.components != std::vector<Components>{Components::Alpha}) {
			fail("OpenFX fixes the brush clip to alpha", clip);
		}
	}
	return params_.finish();
}

OFXGRIP_NAMESPACE_END
