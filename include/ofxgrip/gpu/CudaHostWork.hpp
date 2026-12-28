// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  CudaHostWork.hpp
	@brief The wait for a host's own CUDA work on the frames it hands over.

	Introduced in OfxGrip 0.5.0. A host that gives a render a stream orders its work on that
	stream. A host that gives none can still have a copy into the source on a stream of its own
	(Q-RESOLVE-058). The default stream does not wait for a stream made with
	`CU_STREAM_NON_BLOCKING`, so only a wait for the whole context makes the frame complete.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/gpu/CudaDriver.hpp>

OFXGRIP_NAMESPACE_BEGIN

namespace cuda {

/*! Waits for all work in the current context when `stream`, the host's, is null. Without a driver
    or a current context there is nothing to wait for. A null `driver` is the machine's driver. */
Error cudaFinishHostWork(void* stream, const CudaDriver* driver = nullptr);

}  // namespace cuda

OFXGRIP_NAMESPACE_END
