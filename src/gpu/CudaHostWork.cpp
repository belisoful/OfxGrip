// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/gpu/CudaHostWork.hpp>

#include <string>

OFXGRIP_NAMESPACE_BEGIN

namespace cuda {

Error cudaFinishHostWork(void* stream, const CudaDriver* driver)
{
	if (stream != nullptr) {
		return Error::none();
	}
	if (driver == nullptr) {
		driver = CudaDriver::system();
	}
	void* context = nullptr;
	if (driver == nullptr || !driver->complete() || driver->ctxGetCurrent(&context) != kCudaSuccess || context == nullptr) {
		return Error::none();
	}
	if (const CudaResult r = driver->ctxSynchronize(); r != kCudaSuccess) {
		return Error::make(ErrorCode::Render, "The host's CUDA work did not finish").with("cudaResult", std::to_string(r));
	}
	return Error::none();
}

}  // namespace cuda

OFXGRIP_NAMESPACE_END
