// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  KernelProgram.hpp
	@brief The Slang kernels of an effect, ready to run: their parameters and image clips, their build
	       for each API, and the call that runs one over a frame.

	Introduced in OfxGrip 0.5.0. `KernelImageEffect` stands on it. Any other archetype can use it too,
	such as a generator whose image a kernel makes.
*/
#pragma once

#include <ofxgrip/core/KernelCatalog.hpp>
#include <ofxgrip/core/KernelLayout.hpp>
#include <ofxgrip/core/KernelMetadata.hpp>
#include <ofxgrip/core/KernelValues.hpp>
#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/gpu/KernelCpu.hpp>
#include <ofxgrip/gpu/KernelEngine.hpp>
#include <ofxgrip/ofx/api/Actions.hpp>
#include <ofxgrip/ofx/effect/Answers.hpp>
#include <ofxgrip/ofx/effect/EffectDescriptor.hpp>
#include <ofxgrip/ofx/effect/HostInstance.hpp>
#include <ofxgrip/ofx/effect/KernelBackends.hpp>
#include <ofxgrip/ofx/effect/RenderFrame.hpp>

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! One kernel, with a parsed build per API. */
struct KernelProgram {
	struct Build {
		const KernelImplementation* implementation{nullptr};
		KernelLayout layout;
		KernelBindingPlan plan;
		Error error;  /*!< Set when the layout or the plan failed. A render on this API fails with it. */
	};
	KernelRecord record;
	KernelMetadata metadata;
	std::map<GpuApi, Build> builds;
	/*! The build for an API, or null. `None` is the CPU build. */
	const Build* build(GpuApi api) const noexcept;
};

/*! The kernels of one effect. Every instance shares them. */
class KernelPrograms {
public:
	KernelPrograms() = default;
	explicit KernelPrograms(const std::vector<KernelRecord>& kernels);
	KernelPrograms(const KernelPrograms&) = delete;
	KernelPrograms& operator=(const KernelPrograms&) = delete;

	/*! Adds a kernel and parses its builds for every API it has an implementation for on this
	    host family and OS. The first kernel is the primary one. */
	Error add(const KernelRecord& record, std::string_view hostFamily = {}, std::string_view os = currentOsName());
	/*! The first failure of the constructor. */
	const Error& error() const noexcept { return error_; }
	const std::vector<KernelProgram>& programs() const noexcept { return programs_; }
	const KernelProgram* find(std::string_view name) const noexcept;
	const KernelProgram* primary() const noexcept { return programs_.empty() ? nullptr : &programs_.front(); }
	const KernelCatalog& catalog() const noexcept { return catalog_; }

	/*! Whether every kernel has a build for an API. */
	bool resolveOn(GpuApi api) const noexcept { return catalog_.everyKernelResolves(api, {}, currentOsName()); }
	/*! Whether this machine runs every kernel on a GPU: the plug-in links a backend for the API, its
	    runtime is present, and it loads each build. A CUDA driver older than the toolkit that built
	    the PTX refuses it. The log gets the reason for a no. */
	bool loadOn(GpuApi api, LogService* log) const;
	/*! Logs each build that failed to parse. */
	void logFailures(LogService& log) const;

private:
	KernelCatalog catalog_;
	std::vector<KernelProgram> programs_;
	Error error_;
};

/*! Whether the engine converts the colourspace of frames on an API, which a colour-managed effect
    needs. The log gets the reason for a no. */
bool kernelsConvertColorOn(GpuApi api, LogService* log);

/*! The backend that runs the kernels of a CPU frame: `setting`, unless the environment variable
    `OFXGRIP_KERNEL_ACCELERATOR` names `vulkan` or `none`. Opens its device. Call it while an effect
    loads or an instance is made, never in a render. */
GpuApi openCpuAccelerator(GpuApi setting, LogService* log);

/*! Declares the parameters of every kernel, with their identifiers, and an optional input clip for
    each `imageref`. A kernel that declares frames gives `Source` temporal access, and a context
    without that clip fails. */
void declareKernels(ContextDescriptor& context, const KernelPrograms& kernels);

/*! The values a kernel runs with: the snapshot's, and what the effect computes for it. */
using KernelValuesOf = std::function<KernelValueMap(const KernelProgram& program)>;

/*! The images an effect makes for a kernel, by the identifiers of their `imageref` values. */
using KernelImageMap = std::map<ParameterId, std::shared_ptr<ImageBuffer>>;
using KernelImagesOf = std::function<KernelImageMap(const KernelProgram& program)>;
/*! A copy of an image in the form a kernel's texture takes: 32-bit float RGBA, with the values as they are.
    An alpha image is black, and an RGB image is opaque. */
std::shared_ptr<ImageBuffer> kernelPicture(const ImageBuffer& image);
/*! Sets the image of an `imageref` value by its key. False when the metadata has no such value.
    @discussion The kernel gets a copy in 32-bit float RGBA with the values as they are: no color
    space conversion changes them. The render scale and the pixel aspect of the image's description
    give its size where a placement shows it. Without an image the texture is unconnected. */
bool setKernelImage(KernelImageMap& images, const KernelMetadata& metadata, std::string_view key, const ImageBuffer& image);

/*! The frames of `Source` the kernels read for a render at `time`: the current one and each declared
    one. Null when no kernel declares any. */
std::optional<ClipFrames> kernelFramesNeeded(const KernelPrograms& kernels, Time time, const RenderInfo& info, const KernelValuesOf& valuesOf);

/*! The clips the kernels' textures without a key read: every clip that has no kernel's key and is no
    mask, in order. */
std::vector<std::string> kernelSourceClips(const KernelPrograms& kernels, const std::deque<ClipDeclaration>& clips);

/*! The region of definition of a clip, in canonical coordinates, or nothing when it has no image. */
using ClipRegion = std::function<std::optional<RectD>(const std::string& clip)>;

/*! The output of kernels that place an image or declare a draw area: the source clips, the images
    where the output shows them, and the areas. An effect without a source clip has the project's
    extent in place of one. Null when no kernel declares either. */
std::optional<RectD> kernelRegionOfDefinition(const KernelPrograms& kernels, const std::vector<std::string>& sources, const ClipRegion& regionOf, const RectD& project, const KernelValuesOf& valuesOf, const KernelImagesOf& imagesOf = {});
/*! The extent of the instance's project, in canonical coordinates. */
RectD projectRegion(HostInstance& host);
/*! The part of each placed image a render of `args.regionOfInterest` shows, with a pixel around it
    for filtering. An image the region does not show is left out. */
std::optional<ClipRegions> kernelRegionsOfInterest(const KernelPrograms& kernels, const ClipRegion& regionOf, const RegionArgs& args, const KernelValuesOf& valuesOf);

/*! One run of a kernel. */
struct KernelRun {
	const KernelProgram& program;
	/*! The parameter values, usually `frame.snapshot.values()`. */
	const KernelValueMap& values;
	/*! The backends keep a compiled kernel under it. The plug-in's identifier and the kernel's name. */
	std::string cacheKey;
	LogService& log;
	/*! The backend for a CPU frame. The CPU backend runs where it fails. */
	GpuApi cpuAccelerator{GpuApi::None};
	/*! The clips the kernel's textures without a key read, in order. Empty is every input that has
	    no key. */
	std::vector<std::string> sources{};
	/*! The images the effect made. */
	KernelImageMap images{};
	/*! Changes the dispatch before it runs. */
	std::function<void(KernelDispatch&)> prepare{};
};

/*! Runs a kernel over the frame's render window, on the API of the frame's output.
    @discussion The frame's colourspace converts to the kernel's and back where the snapshot names
    one. */
Error runKernel(RenderFrame& frame, const KernelRun& run);

OFXGRIP_NAMESPACE_END
