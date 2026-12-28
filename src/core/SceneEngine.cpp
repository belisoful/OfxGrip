// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/SceneEngine.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

OFXGRIP_NAMESPACE_BEGIN

namespace {

struct Rgba {
	float r{0};
	float g{0};
	float b{0};
	float a{0};
};

Rgba over(Rgba top, Rgba under) noexcept
{
	const float keep = 1.0f - top.a;
	return {top.r + under.r * keep, top.g + under.g * keep, top.b + under.b * keep, top.a + under.a * keep};
}

Rgba scaled(Rgba c, float s) noexcept
{
	return {c.r * s, c.g * s, c.b * s, c.a * s};
}

// A pixel as premultiplied RGBA. RGB reads as opaque, and Alpha reads as gray.
Rgba readPixel(const ImageView& image, int x, int y) noexcept
{
	const std::uint8_t* p = image.pixel(x, y);
	if (p == nullptr) {
		return {};
	}
	const BitDepth depth = image.desc.depth;
	switch (image.desc.components) {
	case Components::Alpha: {
		const float a = readComponent(p, depth, 0);
		return {a, a, a, a};
	}
	case Components::RGB:
		return {readComponent(p, depth, 0), readComponent(p, depth, 1), readComponent(p, depth, 2), 1.0f};
	case Components::XY:
		return {readComponent(p, depth, 0), readComponent(p, depth, 1), 0.0f, 1.0f};
	default:
		break;
	}
	Rgba c{readComponent(p, depth, 0), readComponent(p, depth, 1), readComponent(p, depth, 2), readComponent(p, depth, 3)};
	if (image.desc.premultiplication == Premultiplication::Unpremultiplied) {
		c.r *= c.a;
		c.g *= c.a;
		c.b *= c.a;
	}
	return c;
}

void writePixel(const ImageView& image, int x, int y, Rgba c) noexcept
{
	std::uint8_t* p = image.pixel(x, y);
	if (p == nullptr) {
		return;
	}
	const BitDepth depth = image.desc.depth;
	if (image.desc.components == Components::Alpha) {
		writeComponent(p, depth, 0, c.a);
		return;
	}
	if (image.desc.premultiplication == Premultiplication::Unpremultiplied && c.a > 0) {
		c.r /= c.a;
		c.g /= c.a;
		c.b /= c.a;
	}
	writeComponent(p, depth, 0, c.r);
	writeComponent(p, depth, 1, c.g);
	if (image.desc.components != Components::XY) {
		writeComponent(p, depth, 2, c.b);
	}
	if (image.desc.components == Components::RGBA) {
		writeComponent(p, depth, 3, c.a);
	}
}

RectI extentOf(const ImageDesc& desc) noexcept
{
	return desc.regionOfDefinition.empty() ? desc.bounds : desc.regionOfDefinition;
}

// Bilinear between texel centers, each texel premultiplied first, with the edge texels held
// outside the image as a clamp-to-edge sampler holds them.
Rgba sampleBilinear(const ImageView& image, const RectI& extent, float u, float v) noexcept
{
	const RectI& b = image.desc.bounds;
	const double sx = extent.x1 + static_cast<double>(u) * extent.width() - 0.5;
	const double sy = extent.y1 + static_cast<double>(v) * extent.height() - 0.5;
	const double fx0 = std::floor(sx);
	const double fy0 = std::floor(sy);
	const int x0 = static_cast<int>(fx0);
	const int y0 = static_cast<int>(fy0);
	const float tx = static_cast<float>(sx - fx0);
	const float ty = static_cast<float>(sy - fy0);
	const auto clampX = [&](int x) { return std::clamp(x, b.x1, b.x2 - 1); };
	const auto clampY = [&](int y) { return std::clamp(y, b.y1, b.y2 - 1); };
	const Rgba a = readPixel(image, clampX(x0), clampY(y0));
	const Rgba c = readPixel(image, clampX(x0 + 1), clampY(y0));
	const Rgba d = readPixel(image, clampX(x0), clampY(y0 + 1));
	const Rgba e = readPixel(image, clampX(x0 + 1), clampY(y0 + 1));
	const auto lerp = [](float p, float q, float t) { return p + (q - p) * t; };
	const auto mix = [&](Rgba p, Rgba q, float t) { return Rgba{lerp(p.r, q.r, t), lerp(p.g, q.g, t), lerp(p.b, q.b, t), lerp(p.a, q.a, t)}; };
	return mix(mix(a, c, tx), mix(d, e, tx), ty);
}

Float3 turnDirection(const Float4x4& m, Float3 v) noexcept
{
	return {m.columns[0].x * v.x + m.columns[1].x * v.y + m.columns[2].x * v.z,
	        m.columns[0].y * v.x + m.columns[1].y * v.y + m.columns[2].y * v.z,
	        m.columns[0].z * v.x + m.columns[1].z * v.y + m.columns[2].z * v.z};
}

// Four samples on a rotated grid inside a pixel.
constexpr std::array<std::array<float, 2>, 4> kSamples{{{0.375f, 0.125f}, {0.875f, 0.375f}, {0.125f, 0.625f}, {0.625f, 0.875f}}};

// How much of a sprite's shape is at a point (lx, ly) from its center.
float shapeWeight(const PlacedSprite& s, float lx, float ly) noexcept
{
	if (s.shape == ParticleShape::Square) {
		return std::abs(lx) <= s.half && std::abs(ly) <= s.half ? 1.0f : 0.0f;
	}
	const float reached = lx * lx + ly * ly;
	const float edge = s.half * s.half;
	if (!(reached < edge)) {
		return 0.0f;
	}
	if (s.shape == ParticleShape::Disc) {
		return 1.0f;
	}
	const float left = 1.0f - reached / edge;
	return left * left;
}

// The mean of a sprite's shape over the four samples of the pixel whose lower-left corner is (x, y).
float spriteCoverage(const PlacedSprite& s, float squeeze, float x, float y) noexcept
{
	float sum = 0;
	for (const auto& [ox, oy] : kSamples) {
		const float dx = (x + ox - s.centerX) * squeeze;
		const float dy = y + oy - s.centerY;
		const float lx = dx * s.cosine + dy * s.sine;
		const float ly = dy * s.cosine - dx * s.sine;
		sum += shapeWeight(s, lx, ly);
	}
	return sum / 4.0f;
}

}  // namespace

void appendSprites(const ParticleSystem& system, const Float4x4& systemToWorld, std::vector<ParticleSprite>& out)
{
	const std::vector<float> sizes = system.renderedSizes();
	const std::vector<Float4> colors = system.renderedColors();
	for (std::size_t i = 0; i < system.count(); ++i) {
		out.push_back({systemToWorld.transformPoint(system.positions()[i]), sizes[i], system.angles()[i], colors[i], system.configuration().shape});
	}
}

Error prepareSceneRaster(const SceneSnapshot& scene, const ImageDesc* source, std::span<const ParticleSprite> particles,
                         const ImageDesc& destination, SceneRaster& out)
{
	out = SceneRaster{};
	const RectI extent = extentOf(destination);
	const double pixelAspect = destination.pixelAspect > 0 ? destination.pixelAspect : 1.0;
	const SceneCamera& camera = scene.camera;
	const float aspect = static_cast<float>(extent.width() * pixelAspect / std::max(1, extent.height()));
	const Float4x4 projection = camera.projection(aspect);
	if (extent.empty() || projection == Float4x4{}) {
		return Error::make(ErrorCode::Value, "The camera has no valid projection for the frame");
	}
	const float p00 = projection.columns[0].x;
	const float p11 = projection.columns[1].y;
	out.extent = extent;
	out.squeeze = static_cast<float>(pixelAspect);
	out.nearPlane = camera.nearPlane;
	out.farPlane = camera.farPlane;

	if (source != nullptr) {
		const RectI sourceExtent = extentOf(*source);
		const double sourceAspect = source->pixelAspect > 0 ? source->pixelAspect : 1.0;
		const Float4x4 toLayer = scene.layerTransform.inverse();
		const CameraRays rays = cameraRays(camera, aspect).value_or(CameraRays{});
		out.drawsLayer = !sourceExtent.empty();
		out.sourceExtent = sourceExtent;
		out.layerWidth = static_cast<float>(sourceExtent.width() * sourceAspect / std::max(1, sourceExtent.height()));
		out.eyeInLayer = toLayer.transformPoint(rays.eye);
		out.rayPerX = turnDirection(toLayer, rays.perX);
		out.rayPerY = turnDirection(toLayer, rays.perY);
		out.rayBase = turnDirection(toLayer, rays.base);
	}

	const Float4x4 view = camera.worldToCamera();
	out.sprites.reserve(particles.size());
	for (const ParticleSprite& sprite : particles) {
		const Float3 p = view.transformPoint(sprite.position);
		const float depth = -p.z;
		if (!(sprite.size > 0) || !(depth >= out.nearPlane) || !(depth <= out.farPlane)) {
			continue;
		}
		const float ndcX = p.x * p00 / depth;
		const float ndcY = p.y * p11 / depth;
		const float alpha = std::clamp(sprite.color.w, 0.0f, 1.0f);
		PlacedSprite s;
		s.depth = depth;
		s.centerX = static_cast<float>(extent.x1 + (ndcX + 1.0) * 0.5 * extent.width());
		s.centerY = static_cast<float>(extent.y1 + (ndcY + 1.0) * 0.5 * extent.height());
		s.half = 0.5f * sprite.size * p11 / depth * 0.5f * static_cast<float>(extent.height());
		s.cosine = std::cos(sprite.angle);
		s.sine = std::sin(sprite.angle);
		s.shape = sprite.shape;
		s.color = {std::clamp(sprite.color.x, 0.0f, 1.0f) * alpha, std::clamp(sprite.color.y, 0.0f, 1.0f) * alpha,
		           std::clamp(sprite.color.z, 0.0f, 1.0f) * alpha, alpha};
		out.sprites.push_back(s);
	}
	std::stable_sort(out.sprites.begin(), out.sprites.end(), [](const PlacedSprite& a, const PlacedSprite& b) { return a.depth > b.depth; });
	return Error::none();
}

namespace {

/*! A coordinate as a pixel of a range. A particle close to the camera reaches past every integer. */
int pixelWithin(float coordinate, int first, int last) noexcept
{
	if (!(coordinate > static_cast<float>(first))) {
		return first;
	}
	return coordinate >= static_cast<float>(last) ? last : static_cast<int>(coordinate);
}

}  // namespace

Error CpuSceneEngine::render(const SceneRenderRequest& request)
{
	const ImageView& destination = request.destination;
	if (!destination.valid()) {
		return Error::make(ErrorCode::Value, "The destination has no pixels");
	}
	const bool drawsLayer = request.drawsLayer && request.source.valid();
	SceneRaster raster;
	if (Error e = prepareSceneRaster(request.scene, drawsLayer ? &request.source.desc : nullptr, request.particles, destination.desc, raster)) {
		destination.clear();
		return e;
	}
	const RectI bounds = destination.desc.bounds;
	const RectI& extent = raster.extent;
	const std::size_t width = static_cast<std::size_t>(bounds.width());
	const std::size_t count = width * static_cast<std::size_t>(bounds.height());
	std::vector<Rgba> accumulated(count);
	std::vector<Rgba> layer(count);
	std::vector<float> layerDepth(count, std::numeric_limits<float>::infinity());
	std::vector<std::uint8_t> layerApplied(count, 0);
	const auto indexOf = [&](int x, int y) { return static_cast<std::size_t>(y - bounds.y1) * width + static_cast<std::size_t>(x - bounds.x1); };

	if (raster.drawsLayer) {
		const Float3 eye = raster.eyeInLayer;
		for (int y = bounds.y1; y < bounds.y2; ++y) {
			const float ndcY = (static_cast<float>(y) + 0.5f - static_cast<float>(extent.y1)) / static_cast<float>(extent.height()) * 2.0f - 1.0f;
			for (int x = bounds.x1; x < bounds.x2; ++x) {
				const float ndcX = (static_cast<float>(x) + 0.5f - static_cast<float>(extent.x1)) / static_cast<float>(extent.width()) * 2.0f - 1.0f;
				const Float3 ray = raster.rayPerX * ndcX + raster.rayPerY * ndcY + raster.rayBase;
				if (std::abs(ray.z) <= 1e-12f) {
					continue;
				}
				const float t = -eye.z / ray.z;
				if (t < raster.nearPlane || t > raster.farPlane) {
					continue;
				}
				const Float3 hit = eye + ray * t;
				const float u = hit.x / raster.layerWidth + 0.5f;
				const float v = hit.y + 0.5f;
				if (u < 0 || u > 1 || v < 0 || v > 1) {
					continue;
				}
				const std::size_t i = indexOf(x, y);
				layer[i] = sampleBilinear(request.source, raster.sourceExtent, u, v);
				layerDepth[i] = t;
			}
		}
	}

	const float squeeze = raster.squeeze;
	for (const PlacedSprite& s : raster.sprites) {
		const float reach = s.half * 1.41421356f;
		const int x1 = pixelWithin(std::floor(s.centerX - reach / squeeze), bounds.x1, bounds.x2);
		const int x2 = pixelWithin(std::ceil(s.centerX + reach / squeeze) + 1.0f, bounds.x1, bounds.x2);
		const int y1 = pixelWithin(std::floor(s.centerY - reach), bounds.y1, bounds.y2);
		const int y2 = pixelWithin(std::ceil(s.centerY + reach) + 1.0f, bounds.y1, bounds.y2);
		const Rgba color{s.color.x, s.color.y, s.color.z, s.color.w};
		for (int y = y1; y < y2; ++y) {
			for (int x = x1; x < x2; ++x) {
				const float coverage = spriteCoverage(s, squeeze, static_cast<float>(x), static_cast<float>(y));
				if (coverage <= 0) {
					continue;
				}
				const std::size_t i = indexOf(x, y);
				if (layerApplied[i] == 0 && layerDepth[i] > s.depth) {
					accumulated[i] = over(layer[i], accumulated[i]);
					layerApplied[i] = 1;
				}
				accumulated[i] = over(scaled(color, coverage), accumulated[i]);
			}
		}
	}

	for (int y = bounds.y1; y < bounds.y2; ++y) {
		for (int x = bounds.x1; x < bounds.x2; ++x) {
			const std::size_t i = indexOf(x, y);
			if (layerApplied[i] == 0) {
				accumulated[i] = over(layer[i], accumulated[i]);
			}
			writePixel(destination, x, y, accumulated[i]);
		}
	}
	return Error::none();
}

#if !defined(__APPLE__)
std::unique_ptr<SceneEngine> makeSceneKitEngine(SceneKitContent, SceneKitPhysics)
{
	return nullptr;
}

std::size_t installSceneKitInteractionField(void*, const ParticleInteraction&)
{
	return 0;
}

bool setSceneKitParticleInteraction(void*, const std::optional<ParticleInteraction>&)
{
	return false;
}

std::shared_ptr<InteractionField> sceneKitInteractionFieldState(void*)
{
	return nullptr;
}
#endif

OFXGRIP_NAMESPACE_END
