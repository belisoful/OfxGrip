// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Runs one class of effect in the mini host and compares pixels on the CPU and on each GPU.
#pragma once

#include "FeatureRig.hpp"

#include <ofxgrip/minihost/CudaDevice.hpp>
#if defined(OFXGRIP_HAS_METAL)
#include <ofxgrip/gpu/MetalBackend.hpp>
#endif
#if defined(OFXGRIP_HAS_OPENCL)
#include <ofxgrip/gpu/OpenCLBackend.hpp>
#endif

#include <array>
#include <functional>
#include <memory>

namespace ofxgrip::testing {

using Pixel = std::array<float, 4>;

inline constexpr int kWidth = 12;
inline constexpr int kHeight = 6;

using PixelFunction = std::function<Pixel(int x, int y)>;

inline std::shared_ptr<ImageBuffer> paint(const PixelFunction& color, Components components = Components::RGBA, const RectI& bounds = {0, 0, kWidth, kHeight}, Premultiplication alpha = Premultiplication::Premultiplied)
{
	ImageDesc desc;
	desc.premultiplication = alpha;
	desc.bounds = bounds;
	desc.regionOfDefinition = bounds;
	desc.depth = BitDepth::Float;
	desc.components = components;
	auto image = std::make_shared<ImageBuffer>(desc);
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		for (int x = bounds.x1; x < bounds.x2; ++x) {
			const Pixel pixel = color(x, y);
			for (std::size_t c = 0; c < componentCount(components); ++c) {
				writeComponent(image->view().pixel(x, y), BitDepth::Float, c, pixel[c]);
			}
		}
	}
	return image;
}

inline std::shared_ptr<ImageBuffer> flat(Pixel color, Components components = Components::RGBA, const RectI& bounds = {0, 0, kWidth, kHeight}, Premultiplication alpha = Premultiplication::Premultiplied)
{
	return paint([color](int, int) { return color; }, components, bounds, alpha);
}

inline void expectPixel(const minihost::RenderResult& result, int x, int y, Pixel expected, float tolerance = 1e-6f)
{
	ASSERT_TRUE(result.ok());
	for (std::size_t c = 0; c < 4; ++c) {
		EXPECT_NEAR(readComponent(result.image.view().pixel(x, y), result.image.desc().depth, c), expected[c], tolerance) << "at " << x << "," << y << " channel " << c;
	}
}

inline minihost::HostOptions gpuHost(minihost::HostOptions options = minihost::HostOptions::spec())
{
	options.metalRenderSupported = true;
	options.openCLRenderSupported = true;
	options.cudaRenderSupported = true;
	return options;
}

/*! Whether this machine renders a kernel on an API. The checked-in PTX needs a driver of CUDA 12.8. */
inline bool hasDevice(GpuApi api)
{
#if defined(OFXGRIP_HAS_METAL)
	if (api == GpuApi::Metal) {
		return metal::MetalContext::systemDefault() != nullptr;
	}
#endif
#if defined(OFXGRIP_HAS_OPENCL)
	if (api == GpuApi::OpenCL) {
		return opencl::OpenCLContext::systemDefault() != nullptr;
	}
#endif
	if (api == GpuApi::Cuda) {
		const cuda::CudaDriver* driver = cuda::CudaDriver::system();
		return driver != nullptr && driver->version() >= 12080 && minihost::CudaDevice::systemDefault() != nullptr;
	}
	return api == GpuApi::None;
}

/*! Runs `check` on the CPU's frame and on the frame of each GPU of this machine. The GPU frames are
    rendered in tiles. A device that hands the frame to the CPU fails the test, so a kernel that does
    not build is seen. `without` is an API the effect has no kernel for, whose frame the CPU renders. */
inline void onEveryApi(minihost::Instance& instance, const std::function<void(const minihost::RenderResult&)>& check, minihost::RenderRequest request = {}, GpuApi without = GpuApi::None)
{
	for (const GpuApi api : {GpuApi::None, GpuApi::Metal, GpuApi::OpenCL, GpuApi::Cuda}) {
		SCOPED_TRACE(std::string(toString(api)));
		request.gpu = api;
		request.tileSize = api == GpuApi::None ? 0 : 5;
		const minihost::RenderResult result = instance.render(request);
		ASSERT_TRUE(result.ok());
		// The mini host hands out CUDA frames in one format.
		const bool format = api != GpuApi::Cuda || (request.depth == BitDepth::Float && request.components == Components::RGBA);
		if (!result.wasIdentity && format && hasDevice(api)) {
			EXPECT_EQ(toString(result.gpu), toString(api == without ? GpuApi::None : api)) << "the frame came from another device";
		}
		if (result.gpu == api || api == without) {
			check(result);
		}
	}
}

/*! A host with one effect of class `E`, and instances of it. */
template <typename E>
class EffectRig {
public:
	explicit EffectRig(minihost::HostOptions options = gpuHost()) : host(std::move(options))
	{
		PluginRegistry::instance().clear();
		project.width = kWidth;
		project.height = kHeight;
		project.lastFrame = 9;
		EffectRegistration registration;
		registration.identifier = "com.belisoful.ofxgrip.test.rig";
		const int index = registerEffect<E>(std::move(registration));
		EXPECT_GE(index, 0);
		EXPECT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/rig.ofx.bundle"), kOfxStatOK);
		EXPECT_EQ(host.describe(), kOfxStatOK);
	}
	EffectRig(const EffectRig&) = delete;
	EffectRig& operator=(const EffectRig&) = delete;
	~EffectRig()
	{
		instance.reset();
		host.unload();
		PluginRegistry::instance().clear();
	}
	/*! Opens an instance in a context. */
	minihost::Instance& open(const char* context)
	{
		instance.reset();
		instance = host.createInstance(context, project);
		EXPECT_NE(instance, nullptr);
		return *instance;
	}
	/*! Saves the instance, closes it, and opens it from what the project holds. */
	minihost::Instance& reopen(const char* context)
	{
		instance->prepareToSave();
		std::unique_ptr<minihost::Instance> opened = host.createInstance(context, project, {}, [this](minihost::ParamSet& params) { instance->copySavedTo(params); });
		EXPECT_NE(opened, nullptr);
		instance = std::move(opened);
		return *instance;
	}
	E& effect() const { return *static_cast<E*>(static_cast<ImageEffect*>(instance->props().getPointer(kOfxPropInstanceData))); }

	minihost::MiniHost host;
	minihost::Project project;
	std::unique_ptr<minihost::Instance> instance;
};

}  // namespace ofxgrip::testing
