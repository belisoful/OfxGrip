// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/minihost/CudaDevice.hpp>

#include <cstdint>
#include <string>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN
namespace minihost {

using cuda::CudaResult;
using cuda::kCudaSuccess;

namespace {

Error failed(const char* function, CudaResult result)
{
	return Error::make(ErrorCode::HostCall, std::string(function) + " failed").with("cudaResult", std::to_string(result));
}

template <typename F>
void resolve(const char* name, F& out) noexcept
{
	out = reinterpret_cast<F>(cuda::CudaDriver::systemFunction(name));
}

}  // namespace

bool CudaHostFunctions::complete() const noexcept
{
	return driver != nullptr && driver->complete() && deviceGet != nullptr && primaryContextRetain != nullptr && primaryContextRelease != nullptr && contextSetCurrent != nullptr && streamCreate != nullptr
	       && streamDestroy != nullptr;
}

CudaHostFunctions CudaHostFunctions::system() noexcept
{
	CudaHostFunctions functions;
	functions.driver = cuda::CudaDriver::system();
	resolve("cuDeviceGet", functions.deviceGet);
	resolve("cuDevicePrimaryCtxRetain", functions.primaryContextRetain);
	resolve("cuDevicePrimaryCtxRelease_v2", functions.primaryContextRelease);
	resolve("cuCtxSetCurrent", functions.contextSetCurrent);
	resolve("cuStreamCreate", functions.streamCreate);
	resolve("cuStreamDestroy_v2", functions.streamDestroy);
	return functions;
}

std::shared_ptr<CudaDevice> CudaDevice::open(const CudaHostFunctions& functions, Error& error)
{
	if (!functions.complete()) {
		error = Error::make(ErrorCode::MissingHostFeature, "No CUDA driver is installed, or it lacks a function");
		return nullptr;
	}
	const std::shared_ptr<CudaDevice> device(new CudaDevice(functions));
	if (const CudaResult r = functions.deviceGet(&device->device_, 0); r != kCudaSuccess) {
		error = failed("cuDeviceGet", r);
		return nullptr;
	}
	void* context = nullptr;
	if (const CudaResult r = functions.primaryContextRetain(&context, device->device_); r != kCudaSuccess) {
		error = failed("cuDevicePrimaryCtxRetain", r);
		return nullptr;
	}
	device->context_ = context;
	const Current current(device.get());
	if (!current.ok()) {
		error = Error::make(ErrorCode::HostCall, "The CUDA context did not become current");
		return nullptr;
	}
	if (const CudaResult r = functions.streamCreate(&device->stream_, 0); r != kCudaSuccess) {
		device->stream_ = nullptr;
		error = failed("cuStreamCreate", r);
		return nullptr;
	}
	error = Error::none();
	return device;
}

std::shared_ptr<CudaDevice> CudaDevice::systemDefault()
{
	// Never destroyed: the driver may be gone when the statics of the process are.
	static const auto* const device = [] {
		Error error;
		return new std::shared_ptr<CudaDevice>(open(CudaHostFunctions::system(), error));
	}();
	return *device;
}

CudaDevice::~CudaDevice()
{
	if (stream_ != nullptr) {
		const Current current(this);
		functions_.streamDestroy(stream_);
	}
	if (context_ != nullptr) {
		functions_.primaryContextRelease(device_);
	}
}

CudaDevice::Current::Current(const CudaDevice* device) noexcept : device_(device)
{
	if (device_ == nullptr) {
		return;
	}
	if (device_->functions_.driver->ctxGetCurrent(&before_) != kCudaSuccess) {
		before_ = nullptr;
	}
	ok_ = device_->functions_.contextSetCurrent(device_->context_) == kCudaSuccess;
}

CudaDevice::Current::~Current()
{
	if (device_ != nullptr) {
		device_->functions_.contextSetCurrent(before_);
	}
}

CudaDevice::Buffer::Buffer(Buffer&& other) noexcept : device_(other.device_), pointer_(std::exchange(other.pointer_, 0))
{
}

CudaDevice::Buffer& CudaDevice::Buffer::operator=(Buffer&& other) noexcept
{
	std::swap(device_, other.device_);
	std::swap(pointer_, other.pointer_);
	return *this;
}

CudaDevice::Buffer::~Buffer()
{
	if (pointer_ != 0) {
		device_->functions_.driver->memFree(pointer_);
	}
}

void* CudaDevice::Buffer::handle() const noexcept
{
	return reinterpret_cast<void*>(static_cast<std::uintptr_t>(pointer_));
}

Error CudaDevice::upload(const void* data, std::size_t bytes, Buffer& out) const
{
	Buffer buffer;
	buffer.device_ = this;
	if (const CudaResult r = functions_.driver->memAlloc(&buffer.pointer_, bytes); r != kCudaSuccess) {
		buffer.pointer_ = 0;
		return failed("cuMemAlloc", r);
	}
	if (const CudaResult r = functions_.driver->memcpyHtoD(buffer.pointer_, data, bytes); r != kCudaSuccess) {
		return failed("cuMemcpyHtoD", r);
	}
	out = std::move(buffer);
	return Error::none();
}

Error CudaDevice::finish(void* stream) const
{
	const CudaResult r = functions_.driver->streamSynchronize(stream);
	return r == kCudaSuccess ? Error::none() : failed("cuStreamSynchronize", r);
}

Error CudaDevice::read(const Buffer& from, void* data, std::size_t bytes) const
{
	cuda::CudaMemcpy2D copy;
	copy.sourceType = cuda::kCudaMemoryDevice;
	copy.sourceDevice = from.pointer_;
	copy.destinationType = cuda::kCudaMemoryHost;
	copy.destinationHost = data;
	copy.sourcePitch = copy.destinationPitch = copy.widthBytes = bytes;
	copy.height = 1;
	const CudaResult r = functions_.driver->memcpy2D(&copy);
	return r == kCudaSuccess ? Error::none() : failed("cuMemcpy2D", r);
}

}  // namespace minihost
OFXGRIP_NAMESPACE_END
