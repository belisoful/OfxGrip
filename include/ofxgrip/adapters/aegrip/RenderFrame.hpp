// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  RenderFrame.hpp
	@brief The pixels of one render: the layers `preRender` requested, and the output.

	Introduced in OfxGrip 0.5.0. Positions are layer pixels with y down, as in `PreRender`. Color is
	straight: it is not multiplied by alpha. Where the host hands over premultiplied color, the adapter
	divides it before the render and multiplies the output after it.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/HostProfile.hpp>
#include <ofxgrip/adapters/aegrip/LayerGrid.hpp>
#include <ofxgrip/adapters/aegrip/PixelF.hpp>
#include <ofxgrip/adapters/aegrip/PixelRect.hpp>
#include <ofxgrip/adapters/aegrip/RenderSnapshot.hpp>
#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/core/Watermark.hpp>
#include <ofxgrip/gpu/KernelEngine.hpp>
#include <ofxgrip/ofx/effect/RenderFrame.hpp>

#include <cstddef>
#include <functional>
#include <initializer_list>
#include <span>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

class EffectDeclaration;

/*! One image of a render. An image without pixels reads as transparent black. */
class FrameImage {
public:
	FrameImage() = default;
	FrameImage(KernelImage image, const LayerGrid& grid) : image_(std::move(image)), grid_(grid), bounds_(image_.connected ? grid.fromPixels(image_.bounds()) : PixelRect{}) {}

	const PixelRect& bounds() const noexcept { return bounds_; }
	BitDepth depth() const noexcept { return image_.desc().depth; }
	bool empty() const noexcept { return !image_.connected || bounds_.empty(); }
	bool isGpu() const noexcept { return image_.isGpu(); }

	/*! A pixel of a CPU image. Transparent black outside the bounds. */
	PixelF at(int x, int y) const noexcept;
	/*! The color at a point, blended from the four pixels around it by their alpha. The center of the
	    pixel (0, 0) is at (0.5, 0.5). */
	PixelF sample(double x, double y) const noexcept;
	/*! Reads pixels from (left, y) rightward. Pixels outside the bounds are transparent black. */
	void readRow(int left, int y, std::span<PixelF> out) const noexcept;
	/*! Writes pixels from (left, y) rightward. Pixels outside the bounds are dropped. An integer
	    format clamps to 0 through 1 and rounds. */
	void writeRow(int left, int y, std::span<const PixelF> in) const noexcept;

	/*! The image as the kernel engine takes it, in OpenFX's pixels. */
	const KernelImage& forKernel() const noexcept { return image_; }

private:
	std::uint8_t* address(int x, int y) const noexcept;
	KernelImage image_;
	LayerGrid grid_;
	PixelRect bounds_;
};

/*! The object `Effect::render` works with. Its functions are safe on several threads at once. */
class RenderFrame {
public:
	const RenderSnapshot& snapshot() const noexcept { return snapshot_; }
	const RenderInfo& info() const noexcept { return snapshot_.info(); }
	const HostProfile& profile() const noexcept { return profile_; }

	/*! A parameter's value at the frame's time. */
	template <typename Handle>
	decltype(auto) value(Handle handle) const
	{
		return snapshot_.value(handle);
	}
	/*! The key of the chosen popup entry. */
	const std::string& entry(PopupParam popup) const { return snapshot_.entry(popup); }
	/*! The path of a path parameter, as `RenderSnapshot::path` gives it. */
	const PathData& path(PathParam path) const { return snapshot_.path(path); }
	/*! The author's sequence data as it was at pre-render. */
	template <FlatValue T>
	const T& instanceData() const
	{
		return snapshot_.template instanceData<T>();
	}
	/*! What `PreRender::keep` stored. */
	template <typename T>
	const T& kept() const
	{
		return snapshot_.template kept<T>();
	}

	/*! The output pixels to write. */
	const PixelRect& area() const noexcept { return area_; }
	const FrameImage& output() const noexcept { return output_; }
	/*! A layer `preRender` requested. Empty for a layer parameter set to None. */
	const FrameImage& layer(LayerRequest request) const;
	/*! Whether the frame lives on a GPU. Then only a kernel reads or writes it. */
	bool isGpu() const noexcept { return output_.isGpu(); }
	/*! Whether to stop. `forEachPixel` and a kernel ask by themselves. */
	bool aborted() const { return native_.abortRequested(); }
	/*! The threads of this render. */
	ThreadingService& threading() const noexcept { return native_.threading(); }

	/*! Computes every output pixel: `work(x, y)` returns its color. Rows run on several threads. The
	    result is `Cancelled` when the host stopped the render. */
	template <typename Work>
	Error forEachPixel(const Work& work) const
	{
		return forEachRow([&](int left, int y, std::span<PixelF> row) {
			for (std::size_t i = 0; i < row.size(); ++i) {
				row[i] = work(left + static_cast<int>(i), y);
			}
		});
	}
	/*! Computes every output pixel from the pixel of a layer at the same place:
	    `work(color, x, y)`. */
	template <typename Work>
	Error forEachPixel(LayerRequest source, const Work& work) const
	{
		const FrameImage& image = layer(source);
		return forEachRow([&](int left, int y, std::span<PixelF> row) {
			image.readRow(left, y, row);
			for (std::size_t i = 0; i < row.size(); ++i) {
				row[i] = work(row[i], left + static_cast<int>(i), y);
			}
		});
	}
	/*! Computes the output a row at a time: `work(left, y, row)` fills the row. */
	Error forEachRow(const std::function<void(int left, int y, std::span<PixelF> row)>& work) const;
	/*! Copies a layer to the output. */
	Error copy(LayerRequest source) const;
	/*! Draws a mark over the output, on the CPU or the GPU. It is placed on the whole frame. */
	Error draw(const Watermark& mark) const;

	/*! Fills in what a kernel dispatch takes from the frame: the destination, the window, the image bounds,
	    the scale, the threads, and the positional sources in order. All are in OpenFX's pixels. */
	void bind(KernelDispatch& dispatch, std::initializer_list<LayerRequest> sources = {LayerRequest{1}}) const;
	/*! A layer as an image that `KernelDispatch::keyedImages` or `frames` takes. */
	const KernelImage& kernelImage(LayerRequest request) const { return layer(request).forKernel(); }

	/*! How the layer's pixels lie in OpenFX's. */
	const LayerGrid& grid() const noexcept { return grid_; }
	/*! OfxGrip's frame, for its tools. Its positions are OpenFX's. */
	ofxgrip::RenderFrame& native() const noexcept { return native_; }
	LogService& log() const noexcept { return log_; }

	/*! Finds the images of the snapshot's layers. Null is a layer without pixels. */
	using Images = std::function<const InputImage*(const LayerCheckout& checkout)>;
	/*! Calls the effect's `render`. The framework calls this once per render, on any thread. A render with
	    no output pixels ends at once. */
	static Error run(const EffectDeclaration& declaration, const RenderSnapshot& snapshot, const HostProfile& profile, const LayerGrid& grid, ofxgrip::RenderFrame& native, LogService& log, const Images& images);

private:
	struct Layer {
		LayerRequest request;
		FrameImage image;
	};
	RenderFrame(const RenderSnapshot& snapshot, const HostProfile& profile, const LayerGrid& grid, ofxgrip::RenderFrame& native, LogService& log) noexcept
	: snapshot_(snapshot), profile_(profile), grid_(grid), native_(native), log_(log)
	{
	}

	const RenderSnapshot& snapshot_;
	const HostProfile& profile_;
	const LayerGrid& grid_;
	ofxgrip::RenderFrame& native_;
	LogService& log_;
	PixelRect area_;
	FrameImage output_;
	std::vector<Layer> layers_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
