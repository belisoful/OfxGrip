// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/RenderLiveImage.hpp>

#if defined(OFXGRIP_HAS_METAL)
#include <ofxgrip/gpu/MetalLiveImage.hpp>
#endif
#if defined(OFXGRIP_HAS_OPENCL)
#include <ofxgrip/gpu/OpenCLLiveImage.hpp>
#endif
#if defined(OFXGRIP_HAS_CUDA)
#include <ofxgrip/gpu/CudaLiveImage.hpp>
#endif

#include <utility>

OFXGRIP_NAMESPACE_BEGIN

struct LiveImagePublisher::Impl {
#if defined(OFXGRIP_HAS_METAL)
	explicit Impl(const std::shared_ptr<LiveImageFeed>& feed) : metal(feed) {}
	metal::MetalLivePublisher metal;
#else
	explicit Impl(const std::shared_ptr<LiveImageFeed>&) {}
#endif
};

LiveImagePublisher::LiveImagePublisher(std::shared_ptr<LiveImageFeed> feed)
: feed_(feed != nullptr ? std::move(feed) : std::make_shared<LiveImageFeed>(0)), impl_(std::make_unique<Impl>(feed_))
{
}

LiveImagePublisher::~LiveImagePublisher() = default;

bool LiveImagePublisher::publish(std::size_t slot, const ImageView& image)
{
	return feed_->publish(slot, image);
}

bool LiveImagePublisher::publish(std::size_t slot, const GpuImage& image)
{
	if (slot >= feed_->slotCount() || !feed_->watched()) {
		return false;
	}
#if defined(OFXGRIP_HAS_METAL)
	if (image.api == GpuApi::Metal) {
		return impl_->metal.publish(slot, image);
	}
#endif
#if defined(OFXGRIP_HAS_OPENCL)
	if (image.api == GpuApi::OpenCL) {
		return opencl::openCLLiveImage(*feed_, slot, image).ok();
	}
#endif
#if defined(OFXGRIP_HAS_CUDA)
	if (image.api == GpuApi::Cuda) {
		return cuda::cudaLiveImage(*feed_, slot, image).ok();
	}
#endif
	(void)image;
	return false;
}

bool LiveImagePublisher::publish(std::size_t slot, const InputImage& input)
{
	if (!input.connected) {
		return false;
	}
	return input.isGpu() ? publish(slot, input.gpu) : publish(slot, input.view);
}

bool LiveImagePublisher::publishOutput(std::size_t slot, const RenderFrame& frame)
{
	const ImageDesc& desc = frame.outputIsGpu() ? frame.outputGpu.desc : frame.output.desc;
	const RectI whole = desc.regionOfDefinition.empty() ? desc.bounds : desc.regionOfDefinition;
	if (frame.args.resolvePlanar || whole.empty() || frame.args.renderWindow.intersect(whole) != whole) {
		return false;
	}
	return frame.outputIsGpu() ? publish(slot, frame.outputGpu) : publish(slot, frame.output);
}

OFXGRIP_NAMESPACE_END
