// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/gpu/CudaLiveImage.hpp>

#include <cstdint>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

namespace cuda {

Error cudaLiveImage(LiveImageFeed& feed, std::size_t slot, const GpuImage& image, const CudaDriver* driver)
{
	if (!feed.watched()) {
		return Error::none();
	}
	if (slot >= feed.slotCount()) {
		return Error::make(ErrorCode::BadIndex, "The live image feed has no such slot").with("slot", std::to_string(slot));
	}
	if (driver == nullptr) {
		driver = CudaDriver::system();
	}
	if (driver == nullptr || !driver->complete()) {
		return Error::make(ErrorCode::MissingHostFeature, "No CUDA driver is loaded for a live image");
	}
	const std::size_t rowBytes = image.desc.minimumRowBytes();
	if (image.api != GpuApi::Cuda || image.handle == nullptr || image.desc.bounds.empty() || rowBytes == 0 || image.rowBytes < static_cast<std::ptrdiff_t>(rowBytes)) {
		return Error::make(ErrorCode::Format, "The CUDA frame is unusable for a live image");
	}
	if (CudaResult r = driver->streamSynchronize(image.queue); r != kCudaSuccess) {
		return Error::make(ErrorCode::Render, "The CUDA stream did not drain before the live image").with("cudaResult", std::to_string(r));
	}
	std::vector<std::uint8_t> pixels(rowBytes * static_cast<std::size_t>(image.desc.bounds.height()));
	CudaMemcpy2D copy;
	copy.sourceType = kCudaMemoryDevice;
	copy.sourceDevice = static_cast<CudaDevicePointer>(reinterpret_cast<std::uintptr_t>(image.handle));
	copy.sourcePitch = static_cast<std::size_t>(image.rowBytes);
	copy.destinationType = kCudaMemoryHost;
	copy.destinationHost = pixels.data();
	copy.destinationPitch = rowBytes;
	copy.widthBytes = rowBytes;
	copy.height = static_cast<std::size_t>(image.desc.bounds.height());
	if (CudaResult r = driver->memcpy2D(&copy); r != kCudaSuccess) {
		return Error::make(ErrorCode::Render, "CUDA copied no frame to the host for the live image").with("cudaResult", std::to_string(r));
	}
	ImageView view;
	view.desc = image.desc;
	view.data = pixels.data();
	view.rowBytes = static_cast<std::ptrdiff_t>(rowBytes);
	feed.publish(slot, view);
	return Error::none();
}

}  // namespace cuda

OFXGRIP_NAMESPACE_END
