// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The images and the stages the pixel stage tests of every GPU share.
#pragma once

#include <ofxgrip/gpu/PixelStage.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

namespace ofxgrip::testing {

inline ImageBuffer stagePattern(const RectI& bounds, BitDepth depth, Components components, int seed)
{
	ImageDesc desc;
	desc.bounds = bounds;
	desc.regionOfDefinition = bounds;
	desc.depth = depth;
	desc.components = components;
	desc.premultiplication = Premultiplication::Premultiplied;
	ImageBuffer buffer(desc);
	const ImageView view = buffer.view();
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		for (int x = bounds.x1; x < bounds.x2; ++x) {
			for (std::size_t c = 0; c < componentCount(components); ++c) {
				writeComponent(view.pixel(x, y), depth, c, static_cast<float>(((x + 40) * 7 + (y + 40) * 13 + static_cast<int>(c) * 31 + seed) % 101) / 100.0f);
			}
		}
	}
	return buffer;
}

inline KernelImage stageImage(ImageBuffer& buffer)
{
	KernelImage image;
	image.connected = true;
	image.cpu = buffer.view();
	return image;
}

struct StageCase {
	std::string name;
	PixelStage stage;  /*!< The settings, without images. */
	bool original{true};
	bool mask{true};
};

inline std::vector<StageCase> stageCases()
{
	std::vector<StageCase> cases;
	const auto add = [&cases](const char* name, PixelOperation operation) -> StageCase& {
		StageCase& added = cases.emplace_back();
		added.name = name;
		added.stage.operation = operation;
		return added;
	};
	add("copy", PixelOperation::Copy);
	add("premultiply", PixelOperation::Premultiply);
	add("unpremultiply", PixelOperation::Unpremultiply);
	add("mix", PixelOperation::Blend).stage.mix = 0.25f;
	StageCase& masked = add("masked", PixelOperation::Blend);
	masked.stage.masked = true;
	masked.stage.mix = 0.75f;
	StageCase& inverted = add("inverted", PixelOperation::Blend);
	inverted.stage.masked = true;
	inverted.stage.invertMask = true;
	StageCase& channels = add("channels", PixelOperation::Blend);
	channels.stage.channels = {1, 0, 1, 0};
	StageCase& noMask = add("no mask image", PixelOperation::Blend);
	noMask.stage.masked = true;
	noMask.mask = false;
	StageCase& noOriginal = add("no original", PixelOperation::Blend);
	noOriginal.stage.mix = 0.5f;
	noOriginal.original = false;
	add("over", PixelOperation::Over).stage.mix = 0.6f;
	StageCase& maskedOver = add("masked over", PixelOperation::Over);
	maskedOver.stage.masked = true;
	StageCase& overNothing = add("over no original", PixelOperation::Over);
	overNothing.original = false;
	return cases;
}

/*! Runs every case on the CPU and through `run`, and compares every pixel of the frame.
    @param run Runs a stage whose images are CPU buffers on the GPU. `frame` is the image and the
           destination, and gets the result. */
using GpuRun = std::function<Error(PixelStage stage, ImageBuffer& frame, ImageBuffer* original, ImageBuffer* mask)>;

inline void expectStagesMatchTheCpu(const std::vector<BitDepth>& depths, const std::vector<Components>& layouts, float tolerance, const GpuRun& run)
{
	const RectI bounds{-3, 2, 38, 15};
	for (const BitDepth depth : depths) {
		for (const Components layout : layouts) {
			for (const StageCase& each : stageCases()) {
				for (const RectI& window : {bounds, RectI{4, 5, 31, 11}}) {
					ImageBuffer cpu = stagePattern(bounds, depth, layout, 3);
					ImageBuffer gpu = stagePattern(bounds, depth, layout, 3);
					ImageBuffer original = stagePattern({-3, 2, 38, 13}, depth, layout, 57);
					// Smaller than the frame: the rest of the frame is not covered.
					ImageBuffer mask = stagePattern({2, 4, 30, 12}, depth, Components::Alpha, 11);
					PixelStage stage = each.stage;
					stage.window = window;
					ASSERT_TRUE(run(stage, gpu, each.original ? &original : nullptr, each.mask ? &mask : nullptr).ok()) << each.name;
					stage.image = stageImage(cpu);
					stage.destination = stage.image;
					if (each.original) {
						stage.original = stageImage(original);
					}
					if (each.mask) {
						stage.mask = stageImage(mask);
					}
					ASSERT_TRUE(runPixelStage(stage).ok()) << each.name;
					for (int y = bounds.y1; y < bounds.y2; ++y) {
						for (int x = bounds.x1; x < bounds.x2; ++x) {
							for (std::size_t c = 0; c < componentCount(layout); ++c) {
								const float expected = readComponent(cpu.view().pixel(x, y), depth, c);
								ASSERT_NEAR(readComponent(gpu.view().pixel(x, y), depth, c), expected, tolerance * std::max(1.0f, expected)) << each.name << " " << toString(depth) << " " << toString(layout) << " at " << x << "," << y << " channel " << c;
							}
						}
					}
				}
			}
		}
	}
}

}  // namespace ofxgrip::testing
