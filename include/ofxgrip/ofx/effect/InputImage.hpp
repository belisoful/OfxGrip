// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InputImage.hpp
	@brief The image a clip supplies to a render, and how it is read from the host.

	`InputImage` was introduced in OfxGrip 0.1.0. The header was introduced in 0.5.0.
*/
#pragma once

#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/ofx/api/Actions.hpp>
#include <ofxgrip/ofx/api/PropertySet.hpp>
#include <ofxgrip/ofx/api/Suites.hpp>

#include <string>

OFXGRIP_NAMESPACE_BEGIN

/*! An input clip's image for one render. `connected` is false when the clip reported
    disconnected or returned no image (Q-RESOLVE-002). */
struct InputImage {
	std::string clip;
	/*! The frame the image holds: the render time, or the frame at or before
	    `RenderInfo::sourceTime` for a retimer's `Source`. Introduced in OfxGrip 0.5.0. */
	Time time{0};
	bool connected{false};
	ImageView view;
	GpuImage gpu;
	bool isGpu() const noexcept { return gpu.api != GpuApi::None; }
};

/*! Releases an image the host handed out. Introduced in OfxGrip 0.5.0. */
struct HostImage {
	const Suites* suites{nullptr};
	OfxPropertySetHandle handle{nullptr};
	~HostImage()
	{
		if (handle != nullptr && suites != nullptr) {
			suites->imageEffect->clipReleaseImage(handle);
		}
	}
};

/*! Reads an image's properties into a CPU view or a GPU image, as the render's arguments say. The
    field and the render scale come from the arguments (Q-OFX-ANY-016). Returns whether the image has
    data. Introduced in OfxGrip 0.5.0. */
bool readHostImage(const PropertySet& image, const RenderArgs& args, bool needsIntermediateCopy, ImageView& view, GpuImage& gpu);

/*! The components of an image that has data. A host can state none for the output of a generator
    without an input clip (Q-RESOLVE-046), and the row size then gives the number. Introduced in
    OfxGrip 0.5.0. */
Components imageComponents(const ImageDesc& desc, int rowBytes) noexcept;

OFXGRIP_NAMESPACE_END
