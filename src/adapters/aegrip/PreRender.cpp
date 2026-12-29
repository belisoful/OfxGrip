// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/PreRender.hpp>

#include <ofxgrip/adapters/aegrip/Effect.hpp>

#include <algorithm>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

/*! A mistake in the effect's code. The entry point's catch boundary reports it. */
[[noreturn]] void misuse(std::string why)
{
	throw OfxGripException(Error::make(ErrorCode::Render, "The effect failed.", std::move(why)));
}

}  // namespace

PreRender::PreRender(const EffectDeclaration& declaration, const InstanceView& instance, const RenderInfo& info, PreRenderHost& host)
: declaration_(declaration), host_(host), snapshot_(std::make_shared<RenderSnapshot>())
{
	snapshot_->info_ = info;
	snapshot_->params_ = &declaration.params();
	snapshot_->instanceId_ = instance.id;
	snapshot_->sequenceType_ = instance.type;
	snapshot_->sequence_ = instance.data;
}

Result<std::shared_ptr<const RenderSnapshot>> PreRender::run(const EffectDeclaration& declaration, const InstanceView& instance, const RenderInfo& info, PreRenderHost& host)
{
	PreRender pre(declaration, instance, info, host);
	if (Error error = pre.readAll()) {
		return error;
	}
	if (Error error = declaration.preRender(pre)) {
		return error;
	}
	return std::shared_ptr<const RenderSnapshot>(std::move(pre.snapshot_));
}

Error PreRender::readAll()
{
	for (const ParamSpec& spec : declaration_.params().specs()) {
		if (spec.type == ParamType::Path) {
			Result<PathData> path = host_.readPath(spec, info().time);
			if (!path.ok()) {
				return Error(path.error()).with("parameter", spec.name);
			}
			snapshot_->paths_[spec.id] = std::move(path.value());
		}
		if (!spec.hasValue()) {
			continue;
		}
		try {
			snapshot_->values_[spec.id] = read(spec.id, info().time);
		} catch (const OfxGripException& failure) {
			return failure.error();
		}
	}
	return Error::none();
}

ParamValue PreRender::read(ParameterId id, HostTime time)
{
	const ParamSpec* spec = declaration_.params().find(id);
	if (spec == nullptr) {
		misuse("the parameter " + std::to_string(id) + " is not declared");
	}
	requireOtherTimes(time);
	const Point2D layerSize{static_cast<double>(info().layerWidth), static_cast<double>(info().layerHeight)};
	if (!spec->isOfferedBy(profile())) {
		return spec->initialValue(layerSize);
	}
	ParamValue out;
	if (Error error = host_.read(*spec, time, out)) {
		throw OfxGripException(error.with("parameter", spec->name));
	}
	if (spec->type == ParamType::Arbitrary) {
		return out.arbitrary != nullptr ? out : spec->initialValue(layerSize);
	}
	Result<Value> accepted = spec->acceptStored(out.value);
	if (!accepted.ok()) {
		throw OfxGripException(accepted.error());
	}
	out.value = std::move(accepted.value());
	return out;
}

Error PreRender::replaceValue(ParameterId id, ParamValue value)
{
	const ParamSpec* spec = declaration_.params().find(id);
	if (spec == nullptr || !spec->hasValue()) {
		misuse("the parameter " + std::to_string(id) + " is not declared or has no value");
	}
	if (spec->type != ParamType::Arbitrary) {
		Result<Value> accepted = spec->accept(value.value);
		if (!accepted.ok()) {
			return accepted.error();
		}
		value.value = std::move(accepted.value());
	}
	snapshot_->values_[id] = std::move(value);
	return Error::none();
}

std::optional<CompositionCamera> PreRender::camera(HostTime) const
{
	if (!declaration_.descriptor().readsCamera) {
		misuse("the effect reads the composition's camera, and its descriptor does not state readsCamera");
	}
	return std::nullopt;
}

std::vector<CompositionLight> PreRender::lights(HostTime) const
{
	if (!declaration_.descriptor().readsLights) {
		misuse("the effect reads the composition's lights, and its descriptor does not state readsLights");
	}
	return {};
}

std::optional<RGB> PreRender::background() const
{
	requireDependencies();
	return std::nullopt;
}

std::optional<ClipInfo> PreRender::clip() const
{
	if (!declaration_.descriptor().readsClip) {
		misuse("the effect reads its clip, and its descriptor does not state readsClip");
	}
	return std::nullopt;
}

void PreRender::requireResult() const
{
	if (!hasResult_) {
		misuse("preRender stated no output. Call resultFrom or setResult");
	}
}

void PreRender::requireOtherTimes(HostTime time) const
{
	// The host caches a frame by what it knows the frame reads, so an undeclared read gives stale frames.
	if (time != info().time && !declaration_.descriptor().readsOtherTimes) {
		misuse("the effect reads another time, and its descriptor does not state readsOtherTimes");
	}
}

void PreRender::requireDependencies() const
{
	if (!declaration_.descriptor().mixesDependencies) {
		misuse("the effect uses dependsOn or background, and its descriptor does not state mixesDependencies");
	}
}

LayerExtent PreRender::checkOut(LayerRequest name, ParameterId layer, const PixelRect& area, HostTime time)
{
	if (name.number < 1) {
		misuse("a layer request has a number below 1");
	}
	if (snapshot_->layer(name) != nullptr) {
		misuse("the layer request " + std::to_string(name.number) + " is made twice");
	}
	requireOtherTimes(time);
	const ParamSpec* spec = declaration_.params().find(layer);
	if (layer != kParameterIdRoot && (spec == nullptr || spec->type != ParamType::Layer)) {
		misuse("the layer parameter " + std::to_string(layer) + " is not declared");
	}
	LayerCheckout checkout{name, layer, time, area, {}};
	Result<LayerExtent> answer = host_.checkOut(checkout);
	if (!answer.ok()) {
		throw OfxGripException(answer.error());
	}
	checkout.extent = answer.value();
	snapshot_->layers_.push_back(checkout);
	return checkout.extent;
}

void PreRender::resultFrom(LayerRequest name, double grownBy)
{
	const LayerCheckout* checkout = snapshot_->layer(name);
	if (checkout == nullptr) {
		misuse("resultFrom names a layer that is not requested");
	}
	setResult(checkout->extent.available.grownBy(grownBy), checkout->extent.largest.grownBy(grownBy));
}

void PreRender::setResult(const PixelRect& result, const PixelRect& largest)
{
	snapshot_->result_ = result.intersect(requested());
	if (!largest.contains(snapshot_->result_)) {
		misuse("the largest output does not contain the output of this request");
	}
	snapshot_->largest_ = largest;
	hasResult_ = true;
}

OFXGRIP_AEGRIP_NAMESPACE_END
