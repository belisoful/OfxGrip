// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/FrameKernel.hpp>

#include "features/PremultipliedFrame.hpp"

#include <ofxgrip/core/Transform2D.hpp>
#include <ofxgrip/ofx/effect/RenderStage.hpp>

#include <memory>
#include <string>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

thread_local FrameKernel::Collector* collector = nullptr;

[[noreturn]] void misuse(std::string why)
{
	throw OfxGripException(Error::make(ErrorCode::Render, "The effect failed.", std::move(why)));
}

template <typename Bindings>
void requireValues(const Bindings& bindings, const KernelValueMap& values)
{
	for (const auto& binding : bindings) {
		if (values.count(binding.id) == 0) {
			misuse("the kernel gets no value for " + binding.key);
		}
	}
}

void orThrow(Error error)
{
	if (error) {
		throw OfxGripException(std::move(error));
	}
}

/*! A picture's numbers reach the kernel as they are, so no color conversion changes them. */
KernelImage pictureImage(const ImageBuffer& picture)
{
	KernelImage image;
	std::shared_ptr<ImageBuffer> pixels = kernelPicture(picture);
	image.connected = true;
	image.cpu = pixels->view();
	image.owner = std::move(pixels);
	image.colorManaged = false;
	return image;
}

/*! From a pixel of the frame to the pixel of a placed image that shows there, both OpenFX's. */
Transform2D placed(const KernelRun::Placement& placement, const KernelImage& image, const RenderFrame& frame)
{
	const ImageDesc& desc = image.desc();
	// The host can hand over a part of a layer. Its middle is still the layer's.
	const RectI& extent = image.colorManaged && !desc.regionOfDefinition.empty() ? desc.regionOfDefinition : desc.bounds;
	const Point2D made = image.colorManaged ? frame.info().downsample : desc.renderScale;
	const Point2D scale{placement.scale * frame.info().downsample.x / made.x, placement.scale * frame.info().downsample.y / made.y};
	if (!(scale.x > 0) || !(scale.y > 0)) {
		// Every pixel reads one point outside the image.
		return Transform2D{{0, 0, static_cast<double>(extent.x1 - extent.width()), 0, 0, static_cast<double>(extent.y1 - extent.height()), 0, 0, 1}};
	}
	const Point2D middle{(extent.x1 + extent.x2) / 2.0, (extent.y1 + extent.y2) / 2.0};
	const RectI& layer = frame.grid().pixels();
	const Point2D center{placement.center.x + layer.x1, layer.y2 - placement.center.y};
	return Transform2D::translation(middle) * Transform2D::scaling({1 / scale.x, 1 / scale.y}) * Transform2D::translation({-center.x, -center.y});
}

}  // namespace

FrameKernel::Collector::Collector() noexcept : outer_(collector)
{
	collector = this;
}

FrameKernel::Collector::~Collector()
{
	collector = outer_;
}

FrameKernel::FrameKernel(const EmbeddedKernel& kernel, KernelAlpha alpha) : programs_({kernelRecordFor(kernel)}), alpha_(alpha)
{
	if (programs_.error()) {
		throw OfxGripException(Error(programs_.error()).with("kernel", kernel.name));
	}
	if (collector != nullptr) {
		collector->kernels.push_back(this);
	}
}

bool FrameKernel::loadsOn(GpuApi api, LogService* log) const
{
	return runsOn(api) && (alpha_ == KernelAlpha::Straight || renderStageRunsOn(api)) && programs_.loadOn(api, log);
}

Error FrameKernel::run(const RenderFrame& frame, std::initializer_list<Input> inputs, std::initializer_list<LayerRequest> sources) const
{
	return run(frame, KernelRun{.inputs = inputs, .sources = sources});
}

Error FrameKernel::run(const RenderFrame& frame, const KernelRun& given) const
{
	const KernelProgram& program = *programs_.primary();
	const KernelMetadata& metadata = program.metadata;
	const KernelProgram::Build* build = program.build(frame.isGpu() ? frame.output().forKernel().gpu.api : GpuApi::None);
	if (build == nullptr) {
		return Error::make(ErrorCode::MissingHostFeature, "The effect cannot render on this device.", "the kernel has no build for the frame's API").with("kernel", program.record.name);
	}
	const auto bindingOf = [&metadata](std::string_view key) -> const KernelBinding& {
		const KernelBinding* binding = metadata.bindingForKey(key);
		if (binding == nullptr) {
			misuse("the kernel has no key " + std::string(key));
		}
		return *binding;
	};
	KernelValueMap values;
	for (const Input& input : given.inputs) {
		const KernelBinding& binding = bindingOf(input.first);
		Value value = input.second;
		// The engine scales a point of the project to the frame's pixels.
		if (const Point2D* point = value.tryAs<Point2D>(); point != nullptr && binding.pixelUnits) {
			value = Value(frame.grid().toCanonical(*point));
		}
		values[binding.id] = std::move(value);
	}
	requireValues(build->plan.members, values);
	requireValues(build->plan.constants, values);

	const bool premultiplies = alpha_ == KernelAlpha::Premultiplied;
	const auto imageOf = [&](LayerRequest layer) {
		KernelImage image = frame.kernelImage(layer);
		if (premultiplies) {
			orThrow(premultipliedImage(frame, KernelImage(image), image));
		}
		return image;
	};
	KernelImage drawn;
	if (premultiplies) {
		if (Error error = makePremultipliedImage(frame.output().forKernel(), drawn)) {
			return error;
		}
	}
	const auto bind = [&](KernelDispatch& dispatch) {
		dispatch.window = frame.grid().toPixels(frame.area());
		dispatch.imageBounds = frame.grid().toPixels(frame.snapshot().largestResult());
		if (premultiplies) {
			dispatch.destination = drawn;
		}
		dispatch.sources.clear();
		for (const LayerRequest source : given.sources) {
			dispatch.sources.push_back(imageOf(source));
		}
		dispatch.frames.assign(metadata.frames.size(), KernelImage{});
		for (const auto& [key, layer] : given.layers) {
			if (const int place = metadata.frameIndexForKey(key); place >= 0) {
				dispatch.frames[static_cast<std::size_t>(place)] = imageOf(layer);
			} else {
				dispatch.keyedImages[bindingOf(key).id] = imageOf(layer);
			}
		}
		for (const auto& [key, picture] : given.pictures) {
			if (picture != nullptr) {
				dispatch.keyedImages[bindingOf(key).id] = pictureImage(*picture);
			}
		}
		for (const KernelRun::Placement& placement : given.placements) {
			const ParameterId id = bindingOf(placement.key).id;
			if (const auto found = dispatch.keyedImages.find(id); found != dispatch.keyedImages.end() && found->second.connected) {
				dispatch.placements[id] = placed(placement, found->second, frame);
			}
		}
	};
	if (Error error = runKernel(frame.native(), {.program = program, .values = values, .cacheKey = "aegrip." + program.record.name, .log = frame.log(), .prepare = bind})) {
		return error;
	}
	return premultiplies ? writePremultiplied(frame, drawn) : Error::none();
}

OFXGRIP_AEGRIP_NAMESPACE_END
