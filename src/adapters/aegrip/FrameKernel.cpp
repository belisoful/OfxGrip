// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/FrameKernel.hpp>

#include <string>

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

}  // namespace

FrameKernel::Collector::Collector() noexcept : outer_(collector)
{
	collector = this;
}

FrameKernel::Collector::~Collector()
{
	collector = outer_;
}

FrameKernel::FrameKernel(const EmbeddedKernel& kernel) : programs_({kernelRecordFor(kernel)})
{
	if (programs_.error()) {
		throw OfxGripException(Error(programs_.error()).with("kernel", kernel.name));
	}
	if (collector != nullptr) {
		collector->kernels.push_back(this);
	}
}

Error FrameKernel::run(const RenderFrame& frame, std::initializer_list<Input> inputs, std::initializer_list<LayerRequest> sources) const
{
	const KernelProgram& program = *programs_.primary();
	const KernelProgram::Build* build = program.build(frame.isGpu() ? frame.output().forKernel().gpu.api : GpuApi::None);
	if (build == nullptr) {
		return Error::make(ErrorCode::MissingHostFeature, "The effect cannot render on this device.", "the kernel has no build for the frame's API").with("kernel", program.record.name);
	}
	KernelValueMap values;
	for (const Input& input : inputs) {
		const KernelBinding* binding = program.metadata.bindingForKey(input.first);
		if (binding == nullptr) {
			misuse("the kernel has no key " + std::string(input.first));
		}
		Value value = input.second;
		// The engine scales a point of the project to the frame's pixels.
		if (const Point2D* point = value.tryAs<Point2D>(); point != nullptr && binding->pixelUnits) {
			value = Value(frame.grid().toCanonical(*point));
		}
		values[binding->id] = std::move(value);
	}
	requireValues(build->plan.members, values);
	requireValues(build->plan.constants, values);

	const auto bind = [&](KernelDispatch& dispatch) {
		dispatch.window = frame.grid().toPixels(frame.area());
		dispatch.imageBounds = frame.grid().toPixels(frame.snapshot().largestResult());
		dispatch.sources.clear();
		for (const LayerRequest source : sources) {
			dispatch.sources.push_back(frame.layer(source).forKernel());
		}
	};
	return runKernel(frame.native(), {.program = program, .values = values, .cacheKey = "aegrip." + program.record.name, .log = frame.log(), .prepare = bind});
}

OFXGRIP_AEGRIP_NAMESPACE_END
