// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Checker.cpp
	@brief The OfxGrip sample generator: a checkerboard in two colors.

	The generator has no source. The cell size is in canonical pixels, so a render at a reduced
	scale draws the same pattern smaller. The pattern starts at the canonical origin, so every
	tile and every band computes its cells independently.
*/
#include <ofxgrip/adapters/fxgrip/Plugin.hpp>

#include <algorithm>
#include <cmath>

namespace {

using namespace ofxgrip;
using namespace ofxgrip::fxgrip;

enum : ParameterId {
	kSize = 100,
	kColorA = 101,
	kColorB = 102,
};

EffectManifest makeManifest()
{
	EffectManifest m;
	m.identity.ofxId = "com.belisoful.ofxgrip.checker";
	m.identity.uuid = "6C1B9E54-2F3A-4D7B-8E61-3A9C0D5F7B21";
	m.identity.name = "OfxGrip Checker";
	m.identity.shortName = "Checker";
	m.identity.grouping = "OfxGrip";
	m.identity.description = "Draws a checkerboard in two colors. The OfxGrip sample generator.";
	m.identity.kind = EffectKind::Generator;
	m.version = Version{1, 0, 0};
	m.capabilities.supportsTiles = true;
	m.capabilities.supportsMultiResolution = true;
	m.capabilities.depths = {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float};

	m.parameters.push_back(ParameterSpec::floatParam(kSize, "size", "Cell size", 32.0, 1.0, 4096.0).withDisplayRange(2.0, 256.0).withHint("The width of a cell in pixels."));
	m.parameters.push_back(ParameterSpec::rgbaParam(kColorA, "colorA", "First color", RGBA{1, 1, 1, 1}));
	m.parameters.push_back(ParameterSpec::rgbaParam(kColorB, "colorB", "Second color", RGBA{0, 0, 0, 1}));
	return m;
}

class CheckerEffect final : public Effect {
public:
	Error render(RenderContext& context) override
	{
		if (context.outputIsGpu()) {
			return Error::make(ErrorCode::Unsupported, "The checker renders CPU frames");
		}
		const RenderSnapshot& snapshot = context.snapshot;
		const double size = std::max(1.0, snapshot.number(kSize, 32.0));
		const RGBA a = snapshot.rgba(kColorA, RGBA{1, 1, 1, 1});
		const RGBA b = snapshot.rgba(kColorB, RGBA{0, 0, 0, 1});
		const Point2D scale = snapshot.info().renderScale;
		const double cellX = size * (scale.x > 0 ? scale.x : 1.0);
		const double cellY = size * (scale.y > 0 ? scale.y : 1.0);
		const ImageView& out = context.output;
		const bool alphaOnly = out.desc.components == Components::Alpha;
		const std::size_t components = componentCount(out.desc.components);
		return context.forEachBand([&](const RectI& band) {
			for (int y = band.y1; y < band.y2; ++y) {
				const auto row = static_cast<long long>(std::floor((y + 0.5) / cellY));
				for (int x = band.x1; x < band.x2; ++x) {
					std::uint8_t* dst = out.pixel(x, y);
					if (dst == nullptr) {
						continue;
					}
					const auto column = static_cast<long long>(std::floor((x + 0.5) / cellX));
					const RGBA& color = ((row + column) & 1) == 0 ? a : b;
					const float channels[4] = {static_cast<float>(color.r * color.a), static_cast<float>(color.g * color.a), static_cast<float>(color.b * color.a), static_cast<float>(color.a)};
					for (std::size_t c = 0; c < components; ++c) {
						writeComponent(dst, out.desc.depth, c, alphaOnly ? channels[3] : channels[c]);
					}
				}
			}
		});
	}
};

void registerPlugins()
{
	PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<CheckerEffect>>(makeManifest()));
}

}  // namespace

OFXGRIP_BUNDLE(registerPlugins)
