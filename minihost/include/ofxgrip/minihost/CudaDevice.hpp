// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  CudaDevice.hpp
	@brief The CUDA side of the mini host: a device context, a stream, and frames in device memory.

	Introduced in OfxGrip 0.5.0. The driver library is opened at run time, so the mini host builds
	and runs without NVIDIA software. A test passes its own table of functions to run without a GPU.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/gpu/CudaDriver.hpp>

#include <cstddef>
#include <memory>

OFXGRIP_NAMESPACE_BEGIN
namespace minihost {

/*! The driver functions a host calls. `driver` holds the ones a plug-in calls too. */
struct CudaHostFunctions {
	const cuda::CudaDriver* driver{nullptr};
	cuda::CudaResult (*deviceGet)(int* device, int ordinal){nullptr};
	cuda::CudaResult (*primaryContextRetain)(void** context, int device){nullptr};
	cuda::CudaResult (*primaryContextRelease)(int device){nullptr};
	cuda::CudaResult (*contextSetCurrent)(void* context){nullptr};
	cuda::CudaResult (*streamCreate)(void** stream, unsigned flags){nullptr};
	cuda::CudaResult (*streamDestroy)(void* stream){nullptr};
	/*! `cuLaunchHostFunc`, which only `uploadLate` calls. `complete()` does not require it. */
	cuda::CudaResult (*launchHostFunction)(void* stream, void (*function)(void*), void* data){nullptr};

	bool complete() const noexcept;
	/*! The machine's driver. Incomplete when no NVIDIA driver is installed. */
	static CudaHostFunctions system() noexcept;
};

/*! The primary context of CUDA device 0, and a stream in it. */
class CudaDevice {
public:
	/*! Null, with the reason in `error`, when a function is missing or fails. */
	static std::shared_ptr<CudaDevice> open(const CudaHostFunctions& functions, Error& error);
	/*! The machine's device, or null without one. It lives as long as the process, because a
	    plug-in keeps modules in its context. */
	static std::shared_ptr<CudaDevice> systemDefault();
	CudaDevice(const CudaDevice&) = delete;
	CudaDevice& operator=(const CudaDevice&) = delete;
	~CudaDevice();

	void* stream() const noexcept { return stream_; }

	/*! Makes the context current on the calling thread, and the earlier one again on
	    destruction. A null device changes nothing. */
	class Current {
	public:
		explicit Current(const CudaDevice* device) noexcept;
		Current(const Current&) = delete;
		Current& operator=(const Current&) = delete;
		~Current();
		bool ok() const noexcept { return ok_; }

	private:
		const CudaDevice* device_;
		void* before_{nullptr};
		bool ok_{true};
	};

	/*! Device memory. Freed on destruction, with the context current, once its late copy is done. */
	class Buffer {
	public:
		Buffer() = default;
		Buffer(Buffer&& other) noexcept;
		Buffer& operator=(Buffer&& other) noexcept;
		~Buffer();
		/*! The value of `kOfxImagePropData` for a CUDA frame. */
		void* handle() const noexcept;

	private:
		friend class CudaDevice;
		const CudaDevice* device_{nullptr};
		cuda::CudaDevicePointer pointer_{0};
		cuda::CudaDevicePointer late_{0};  // what a late copy reads
		void* stream_{nullptr};            // the stream it runs on
	};

	/*! Copies bytes into new device memory. The context must be current, as for the calls below. */
	Error upload(const void* data, std::size_t bytes, Buffer& out) const;
	/*! As `upload`, but the memory is zero until a copy fills it, about a tenth of a second later.
	    The copy is on a stream of its own that the default stream does not wait for, as in
	    Resolve (Q-RESOLVE-058). */
	Error uploadLate(const void* data, std::size_t bytes, Buffer& out) const;
	/*! Waits for the work on a stream. Null is the default stream. */
	Error finish(void* stream) const;
	Error read(const Buffer& from, void* data, std::size_t bytes) const;

private:
	explicit CudaDevice(const CudaHostFunctions& functions) : functions_(functions) {}
	CudaHostFunctions functions_;
	int device_{0};
	void* context_{nullptr};
	void* stream_{nullptr};
};

}  // namespace minihost
OFXGRIP_NAMESPACE_END
