// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  OpenCLPixelStage.hpp
	@brief Runs a `PixelStage` on OpenCL frames.

	Introduced in OfxGrip 0.5.0. The kernel works on the `cl_mem` buffers in place, at each frame's
	own depth, and enqueues without waiting, as `ofxGPURender.h` asks.
*/
#pragma once

#include <ofxgrip/gpu/PixelStage.hpp>

OFXGRIP_NAMESPACE_BEGIN

namespace opencl {

Error openCLPixelStage(const PixelStage& stage);

}  // namespace opencl

OFXGRIP_NAMESPACE_END
