// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/KernelBackends.hpp>

#if defined(OFXGRIP_HAS_METAL)
#include <ofxgrip/gpu/MetalKernelBackend.hpp>
#endif
#if defined(OFXGRIP_HAS_VULKAN)
#include <ofxgrip/gpu/VulkanKernelBackend.hpp>
#endif
#if defined(OFXGRIP_HAS_OPENCL)
#include <ofxgrip/gpu/OpenCLKernelBackend.hpp>
#endif
#if defined(OFXGRIP_HAS_CUDA)
#include <ofxgrip/gpu/CudaKernelBackend.hpp>
#endif

OFXGRIP_NAMESPACE_BEGIN

void registerKernelBackends()
{
#if defined(OFXGRIP_HAS_METAL)
	MetalKernelBackend::registerWithEngine();
#endif
#if defined(OFXGRIP_HAS_VULKAN)
	VulkanKernelBackend::registerWithEngine();
#endif
#if defined(OFXGRIP_HAS_OPENCL)
	OpenCLKernelBackend::registerWithEngine();
#endif
#if defined(OFXGRIP_HAS_CUDA)
	CudaKernelBackend::registerWithEngine();
#endif
}

OFXGRIP_NAMESPACE_END
