// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "CudaDeviceContext.hpp"

#include <ofxgrip/gpu/CudaDriver.hpp>

namespace ofxgrip::testing {

namespace {

using cuda::CudaResult;
using cuda::kCudaSuccess;

template <typename F>
F driverFunction(const char* name) noexcept
{
	return reinterpret_cast<F>(cuda::CudaDriver::systemFunction(name));
}

using DeviceGet = CudaResult (*)(int* device, int ordinal);
using PrimaryRetain = CudaResult (*)(void** context, int device);
using PrimaryRelease = CudaResult (*)(int device);
using SetCurrent = CudaResult (*)(void* context);

void releasePrimaryContext(int device) noexcept
{
	PrimaryRelease release = driverFunction<PrimaryRelease>("cuDevicePrimaryCtxRelease_v2");
	if (release == nullptr) {
		release = driverFunction<PrimaryRelease>("cuDevicePrimaryCtxRelease");
	}
	if (release != nullptr) {
		release(device);
	}
}

}  // namespace

CudaDeviceContext::CudaDeviceContext()
{
	if (cuda::CudaDriver::system() == nullptr) {
		reason_ = "No CUDA driver is installed";
		return;
	}
	const DeviceGet deviceGet = driverFunction<DeviceGet>("cuDeviceGet");
	const PrimaryRetain retain = driverFunction<PrimaryRetain>("cuDevicePrimaryCtxRetain");
	const SetCurrent setCurrent = driverFunction<SetCurrent>("cuCtxSetCurrent");
	if (deviceGet == nullptr || retain == nullptr || setCurrent == nullptr) {
		reason_ = "The CUDA driver lacks the primary-context functions";
		return;
	}
	if (const CudaResult r = deviceGet(&device_, 0); r != kCudaSuccess) {
		reason_ = "cuDeviceGet(0) returned " + std::to_string(r);
		return;
	}
	void* context = nullptr;
	if (const CudaResult r = retain(&context, device_); r != kCudaSuccess || context == nullptr) {
		reason_ = "cuDevicePrimaryCtxRetain returned " + std::to_string(r);
		return;
	}
	if (const CudaResult r = setCurrent(context); r != kCudaSuccess) {
		reason_ = "cuCtxSetCurrent returned " + std::to_string(r);
		releasePrimaryContext(device_);
		return;
	}
	context_ = context;
}

CudaDeviceContext::~CudaDeviceContext()
{
	if (context_ == nullptr) {
		return;
	}
	if (const SetCurrent setCurrent = driverFunction<SetCurrent>("cuCtxSetCurrent")) {
		setCurrent(nullptr);
	}
	releasePrimaryContext(device_);
}

}  // namespace ofxgrip::testing
