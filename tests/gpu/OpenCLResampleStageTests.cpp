// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The resampling stage on OpenCL frames against the CPU's. It skips on a machine without OpenCL.
#include <ofxgrip/gpu/OpenCLBackend.hpp>
#include <ofxgrip/gpu/OpenCLResampleStage.hpp>

#include "ResampleStageCases.hpp"

using namespace ofxgrip;
using namespace ofxgrip::opencl;

TEST(OpenCLResampleStage, MatchesTheCpuInEveryLayout)
{
	const std::shared_ptr<OpenCLContext> context = OpenCLContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No OpenCL device";
	}
	const auto upload = [&](const ImageBuffer& buffer, OpenCLBuffer& held) {
		held = context->newBuffer(buffer.bytes().size(), buffer.bytes().data());
		KernelImage image;
		image.connected = true;
		image.gpu.api = GpuApi::OpenCL;
		image.gpu.queue = context->queue();
		image.gpu.handle = held.handle();
		image.gpu.desc = buffer.desc();
		image.gpu.rowBytes = static_cast<std::ptrdiff_t>(buffer.rowBytes());
		return image;
	};
	ofxgrip::testing::expectResamplesMatchTheCpu({BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float}, {Components::RGBA, Components::RGB, Components::Alpha}, 0.01f, [&](ResampleStage stage, ImageBuffer* source, ImageBuffer& out) {
		OpenCLBuffer from;
		OpenCLBuffer to;
		if (source != nullptr) {
			stage.image = upload(*source, from);
		}
		stage.destination = upload(out, to);
		if (Error e = openCLResampleStage(stage)) {
			return e;
		}
		return context->read(to.handle(), 0, out.bytes().size(), out.bytes().data());
	});
}
