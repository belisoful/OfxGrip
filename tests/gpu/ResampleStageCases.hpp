// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The cases the resampling stage tests of every GPU share.
#pragma once

#include <ofxgrip/gpu/ResampleStage.hpp>

#include "PixelStageCases.hpp"

namespace ofxgrip::testing {

/*! Runs a stage whose images are CPU buffers on the GPU. `out` is the destination and gets the
    result. A null image is an unconnected one. */
using ResampleRun = std::function<Error(ResampleStage stage, ImageBuffer* image, ImageBuffer& out)>;

inline void expectResamplesMatchTheCpu(const std::vector<BitDepth>& depths, const std::vector<Components>& layouts, float tolerance, const ResampleRun& run)
{
	Transform2D perspective;
	perspective.m[6] = 0.01;
	const std::vector<std::pair<std::string, Transform2D>> matrices{
	    {"identity", {}},
	    {"half a pixel", Transform2D::translation({0.5, -0.25})},
	    {"rotated", Transform2D::rotation(33).about({12, 7})},
	    {"grown", Transform2D::scaling({0.3, 0.4})},
	    {"shrunk", Transform2D::scaling({2.6, 1.5})},
	    {"perspective", perspective},
	};
	const RectI bounds{-3, 2, 38, 15};
	for (const BitDepth depth : depths) {
		for (const Components layout : layouts) {
			for (const auto& [name, matrix] : matrices) {
				for (const ResampleFilter filter : {ResampleFilter::Nearest, ResampleFilter::Bilinear, ResampleFilter::Cubic}) {
					if (filter == ResampleFilter::Nearest && name != "identity" && name != "half a pixel") {
						continue;  // Two roundings may pick two neighbors.
					}
					for (const bool connected : {true, false}) {
						ImageBuffer source = stagePattern({-1, 0, 25, 14}, depth, layout, 3);
						ImageBuffer cpu = stagePattern(bounds, depth, layout, 57);
						ImageBuffer gpu = stagePattern(bounds, depth, layout, 57);
						ResampleStage stage;
						stage.sourceFromDestination = matrix;
						stage.filter = filter;
						stage.window = {-1, 3, 35, 14};
						ASSERT_TRUE(run(stage, connected ? &source : nullptr, gpu).ok()) << name;
						stage.image = connected ? stageImage(source) : KernelImage{};
						stage.destination = stageImage(cpu);
						ASSERT_TRUE(runResampleStage(stage).ok()) << name;
						for (int y = bounds.y1; y < bounds.y2; ++y) {
							for (int x = bounds.x1; x < bounds.x2; ++x) {
								for (std::size_t c = 0; c < componentCount(layout); ++c) {
									ASSERT_NEAR(readComponent(gpu.view().pixel(x, y), depth, c), readComponent(cpu.view().pixel(x, y), depth, c), tolerance) << name << " filter " << static_cast<int>(filter) << " " << toString(depth) << " " << toString(layout) << " at " << x << "," << y << " channel " << c;
								}
							}
						}
					}
				}
			}
		}
	}
}

}  // namespace ofxgrip::testing
