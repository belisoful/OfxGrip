// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  KernelBuilds.hpp
	@brief The parsed builds of one embedded kernel, one per API.

	Introduced in OfxGrip 0.5.0. The library's own kernels (the colourspace conversion, the Space
	scene renderer, the pixel stage) hold their builds here.
*/
#pragma once

#include <ofxgrip/core/KernelCatalog.hpp>
#include <ofxgrip/core/KernelLayout.hpp>
#include <ofxgrip/core/KernelValues.hpp>
#include <ofxgrip/gpu/KernelCpu.hpp>

#include <map>

OFXGRIP_NAMESPACE_BEGIN

/*! A kernel's build for one API. */
struct KernelBuild {
	const KernelImplementation* implementation{nullptr};
	KernelLayout layout;
	KernelBindingPlan plan;
};

/*! The object is not copied, because a build points into its catalog. */
class KernelBuilds {
public:
	explicit KernelBuilds(const EmbeddedKernel& kernel);
	KernelBuilds(const KernelBuilds&) = delete;
	KernelBuilds& operator=(const KernelBuilds&) = delete;

	const KernelRecord& record() const noexcept { return *record_; }
	/*! The build for an API, or null when the kernel embeds none for it or its layout does not
	    parse. `None` is the CPU build. */
	const KernelBuild* find(GpuApi api) const noexcept;

private:
	KernelCatalog catalog_;
	const KernelRecord* record_;
	std::map<GpuApi, KernelBuild> builds_;
};

OFXGRIP_NAMESPACE_END
