// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/gpu/KernelBuilds.hpp>

#include <ofxgrip/core/KernelMetadata.hpp>

#include <utility>

OFXGRIP_NAMESPACE_BEGIN

KernelBuilds::KernelBuilds(const EmbeddedKernel& kernel)
{
	catalog_.add(kernelRecordFor(kernel));
	record_ = catalog_.find(kernel.name);
	KernelMetadata metadata;
	if (KernelMetadata::scan(record_->slangSource, metadata)) {
		return;
	}
	for (GpuApi api : {GpuApi::None, GpuApi::Metal, GpuApi::Cuda, GpuApi::OpenCL, GpuApi::Vulkan}) {
		KernelBuild build;
		build.implementation = catalog_.resolve(kernel.name, api, {}, currentOsName());
		if (build.implementation == nullptr || KernelLayout::parse(build.implementation->layoutJson, build.layout) || KernelBindingPlan::resolve(build.layout, metadata, build.plan)) {
			continue;
		}
		builds_.emplace(api, std::move(build));
	}
}

const KernelBuild* KernelBuilds::find(GpuApi api) const noexcept
{
	const auto it = builds_.find(api);
	return it == builds_.end() ? nullptr : &it->second;
}

OFXGRIP_NAMESPACE_END
