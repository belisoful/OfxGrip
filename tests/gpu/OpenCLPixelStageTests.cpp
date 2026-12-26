// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The pixel stage on OpenCL frames against the CPU's. It skips on a machine without OpenCL.
#include <ofxgrip/gpu/OpenCLBackend.hpp>
#include <ofxgrip/gpu/OpenCLPixelStage.hpp>

#include "PixelStageCases.hpp"

using namespace ofxgrip;
using namespace ofxgrip::opencl;

TEST(OpenCLPixelStage, MatchesTheCpuInEveryLayout)
{
	const std::shared_ptr<OpenCLContext> context = OpenCLContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No OpenCL device";
	}
	const auto upload = [&](const ImageBuffer& buffer, std::vector<OpenCLBuffer>& held) {
		held.push_back(context->newBuffer(buffer.bytes().size(), buffer.bytes().data()));
		KernelImage image;
		image.connected = true;
		image.gpu.api = GpuApi::OpenCL;
		image.gpu.queue = context->queue();
		image.gpu.handle = held.back().handle();
		image.gpu.desc = buffer.desc();
		image.gpu.rowBytes = static_cast<std::ptrdiff_t>(buffer.rowBytes());
		return image;
	};
	ofxgrip::testing::expectStagesMatchTheCpu({BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float}, {Components::RGBA, Components::RGB, Components::Alpha}, 0.004f, [&](PixelStage stage, ImageBuffer& frame, ImageBuffer* original, ImageBuffer* mask) {
		std::vector<OpenCLBuffer> held;
		stage.image = upload(frame, held);
		stage.destination = stage.image;
		stage.original = original != nullptr ? upload(*original, held) : KernelImage{};
		stage.mask = mask != nullptr ? upload(*mask, held) : KernelImage{};
		if (Error e = openCLPixelStage(stage)) {
			return e;
		}
		return context->read(held.front().handle(), 0, frame.bytes().size(), frame.bytes().data());
	});
}

TEST(OpenCLPixelStage, RefusesAnotherApisFrame)
{
	ImageBuffer buffer = ofxgrip::testing::stagePattern({0, 0, 4, 4}, BitDepth::Float, Components::RGBA, 0);
	PixelStage stage;
	stage.image = ofxgrip::testing::stageImage(buffer);
	stage.destination = stage.image;
	EXPECT_EQ(openCLPixelStage(stage).code(), ErrorCode::InvalidParameter);
}
