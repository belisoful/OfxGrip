// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  OpenCLResampleStage.hpp
	@brief The resampling stage on a host's OpenCL frames.

	Introduced in OfxGrip 0.5.0.
*/
#pragma once

#include <ofxgrip/gpu/ResampleStage.hpp>

OFXGRIP_NAMESPACE_BEGIN

namespace opencl {

/*! Enqueues the stage on the queue of the destination and returns without waiting. */
Error openCLResampleStage(const ResampleStage& stage);

}  // namespace opencl

OFXGRIP_NAMESPACE_END
