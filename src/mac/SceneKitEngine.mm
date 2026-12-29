// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Space scene's SceneKit engine: FxGrip's FxGripSceneKitEffect engine and its Metal backend.
// This module defines no Objective-C class, so several plug-ins in one host process never clash.
#include <ofxgrip/core/SceneEngine.hpp>

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <SceneKit/SceneKit.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <numeric>
#include <optional>
#include <set>
#include <string>
#include <vector>

#if !__has_feature(objc_arc)
#error "src/mac is compiled with -fobjc-arc"
#endif

OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! The largest width and height of a texture that every Metal device takes. Metal ends the process for a
    larger one. */
constexpr int kMaximumTextureSide = 16384;

/*! The device, queue, and renderer pool every SceneKit render shares. Never destroyed: a static
    destructor would run while the host unloads the plug-in. */
struct Shared {
	id<MTLDevice> device;
	id<MTLCommandQueue> queue;
	std::mutex mutex;
	NSMutableArray<SCNRenderer*>* renderers;
	id<MTLTexture> shapes;
};

Shared* shared()
{
	static Shared* made = []() {
		auto* out = new Shared;
		out->device = MTLCreateSystemDefaultDevice();
		out->queue = [out->device newCommandQueue];
		out->renderers = [NSMutableArray array];
		return out;
	}();
	return made->device != nil && made->queue != nil ? made : nullptr;
}

SCNRenderer* borrowRenderer(Shared& s)
{
	std::lock_guard lock(s.mutex);
	SCNRenderer* renderer = s.renderers.lastObject;
	if (renderer != nil) {
		[s.renderers removeLastObject];
		return renderer;
	}
	return [SCNRenderer rendererWithDevice:s.device options:nil];
}

void returnRenderer(Shared& s, SCNRenderer* renderer)
{
	renderer.scene = nil;
	renderer.pointOfView = nil;
	std::lock_guard lock(s.mutex);
	[s.renderers addObject:renderer];
}

SCNMatrix4 sceneMatrix(const Float4x4& m)
{
	SCNMatrix4 out;
	out.m11 = m.columns[0].x; out.m12 = m.columns[0].y; out.m13 = m.columns[0].z; out.m14 = m.columns[0].w;
	out.m21 = m.columns[1].x; out.m22 = m.columns[1].y; out.m23 = m.columns[1].z; out.m24 = m.columns[1].w;
	out.m31 = m.columns[2].x; out.m32 = m.columns[2].y; out.m33 = m.columns[2].z; out.m34 = m.columns[2].w;
	out.m41 = m.columns[3].x; out.m42 = m.columns[3].y; out.m43 = m.columns[3].z; out.m44 = m.columns[3].w;
	return out;
}

/*! A pixel as premultiplied RGBA, as the reference engine reads it. */
std::array<float, 4> premultipliedPixel(const ImageView& image, int x, int y)
{
	const std::uint8_t* p = image.pixel(x, y);
	if (p == nullptr) {
		return {0, 0, 0, 0};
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
	std::array<float, 4> c{readComponent(p, depth, 0), readComponent(p, depth, 1), readComponent(p, depth, 2), readComponent(p, depth, 3)};
	if (image.desc.premultiplication == Premultiplication::Unpremultiplied) {
		c[0] *= c[3];
		c[1] *= c[3];
		c[2] *= c[3];
	}
	return c;
}

/*! The source over its extent as a float texture, top row first, with the edge pixels held
    outside its bounds. SceneKit's alpha blend multiplies by alpha, so the texture holds
    straight color. */
id<MTLTexture> sourceTexture(id<MTLDevice> device, const ImageView& image, const RectI& extent)
{
	MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float
	                                                                             width:static_cast<NSUInteger>(extent.width())
	                                                                            height:static_cast<NSUInteger>(extent.height())
	                                                                         mipmapped:NO];
	d.usage = MTLTextureUsageShaderRead;
	d.storageMode = MTLStorageModeShared;
	id<MTLTexture> texture = [device newTextureWithDescriptor:d];
	if (texture == nil) {
		return nil;
	}
	const RectI& b = image.desc.bounds;
	const std::size_t width = static_cast<std::size_t>(extent.width());
	std::vector<float> row(width * 4);
	for (int r = 0; r < extent.height(); ++r) {
		const int y = std::clamp(extent.y2 - 1 - r, b.y1, b.y2 - 1);
		for (int i = 0; i < extent.width(); ++i) {
			const int x = std::clamp(extent.x1 + i, b.x1, b.x2 - 1);
			std::array<float, 4> c = premultipliedPixel(image, x, y);
			if (c[3] > 0) {
				c[0] /= c[3];
				c[1] /= c[3];
				c[2] /= c[3];
			}
			std::copy(c.begin(), c.end(), row.begin() + static_cast<std::ptrdiff_t>(4 * static_cast<std::size_t>(i)));
		}
		[texture replaceRegion:MTLRegionMake2D(0, static_cast<NSUInteger>(r), width, 1) mipmapLevel:0 withBytes:row.data() bytesPerRow:width * 4 * sizeof(float)];
	}
	return texture;
}

SCNMaterial* unlitMaterial(id contents)
{
	SCNMaterial* material = [SCNMaterial material];
	material.lightingModelName = SCNLightingModelConstant;
	material.doubleSided = YES;
	material.diffuse.contents = contents;
	material.diffuse.minificationFilter = SCNFilterModeLinear;
	material.diffuse.magnificationFilter = SCNFilterModeLinear;
	material.diffuse.mipFilter = SCNFilterModeNone;
	material.diffuse.wrapS = SCNWrapModeClamp;
	material.diffuse.wrapT = SCNWrapModeClamp;
	material.blendMode = SCNBlendModeAlpha;
	material.writesToDepthBuffer = NO;
	material.readsFromDepthBuffer = NO;
	return material;
}

// The shapes texture holds a cell per ParticleShape in a row. A clear margin keeps the filter of
// each level inside a cell.
constexpr int kShapeCount = 3;
constexpr int kShapeCell = 64;
constexpr int kShapeMargin = 8;
constexpr int kShapeLevels = 4;

/*! The shapes as white with the shape in alpha. One geometry then draws every sprite in depth
    order, whatever its shape. */
id<MTLTexture> shapesTexture(Shared& s)
{
	std::lock_guard lock(s.mutex);
	if (s.shapes != nil) {
		return s.shapes;
	}
	MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:kShapeCount * kShapeCell height:kShapeCell mipmapped:YES];
	d.mipmapLevelCount = kShapeLevels;
	d.usage = MTLTextureUsageShaderRead;
	d.storageMode = MTLStorageModeShared;
	id<MTLTexture> texture = [s.device newTextureWithDescriptor:d];
	for (int level = 0; level < kShapeLevels && texture != nil; ++level) {
		const int cell = kShapeCell >> level;
		const int width = kShapeCount * cell;
		const float radius = 0.5f * static_cast<float>(cell) - static_cast<float>(kShapeMargin >> level);
		std::vector<simd_float4> texels(static_cast<std::size_t>(width * cell), simd_make_float4(1, 1, 1, 1));
		for (int y = 0; y < cell; ++y) {
			for (int x = 0; x < cell; ++x) {
				const float away = std::hypot(static_cast<float>(x) + 0.5f - 0.5f * static_cast<float>(cell), static_cast<float>(y) + 0.5f - 0.5f * static_cast<float>(cell));
				const float left = std::max(0.0f, 1.0f - away * away / (radius * radius));
				const auto at = [&](ParticleShape shape) -> simd_float4& { return texels[static_cast<std::size_t>(y * width + static_cast<int>(shape) * cell + x)]; };
				at(ParticleShape::Disc).w = std::clamp(radius - away + 0.5f, 0.0f, 1.0f);
				at(ParticleShape::Soft).w = left * left;
			}
		}
		[texture replaceRegion:MTLRegionMake2D(0, 0, static_cast<NSUInteger>(width), static_cast<NSUInteger>(cell)) mipmapLevel:static_cast<NSUInteger>(level) withBytes:texels.data() bytesPerRow:static_cast<NSUInteger>(width) * sizeof(simd_float4)];
	}
	s.shapes = texture;
	return texture;
}

/*! Camera-facing quads, in the order given, as one geometry with vertex colors. */
SCNNode* quadsNode(Shared& shared, const std::vector<ParticleSprite>& sprites, const std::vector<std::size_t>& order, const Float4x4& cameraToWorld, NSInteger renderingOrder)
{
	if (order.empty()) {
		return nil;
	}
	const Float3 right{cameraToWorld.columns[0].x, cameraToWorld.columns[0].y, cameraToWorld.columns[0].z};
	const Float3 up{cameraToWorld.columns[1].x, cameraToWorld.columns[1].y, cameraToWorld.columns[1].z};
	const bool shaped = std::any_of(order.begin(), order.end(), [&](std::size_t k) { return sprites[k].shape != ParticleShape::Square; });
	id<MTLTexture> shapes = shaped ? shapesTexture(shared) : nil;
	std::vector<SCNVector3> positions;
	std::vector<CGPoint> places;
	std::vector<simd_float4> colors;
	std::vector<std::uint32_t> indices;
	positions.reserve(order.size() * 4);
	colors.reserve(order.size() * 4);
	indices.reserve(order.size() * 6);
	for (std::size_t k : order) {
		const ParticleSprite& s = sprites[k];
		const float h = 0.5f * s.size;
		const float c = std::cos(s.angle);
		const float n = std::sin(s.angle);
		simd_float4 color = simd_make_float4(std::clamp(s.color.x, 0.0f, 1.0f), std::clamp(s.color.y, 0.0f, 1.0f),
		                                           std::clamp(s.color.z, 0.0f, 1.0f), std::clamp(s.color.w, 0.0f, 1.0f));
		if (shapes != nil && color.w > 0) {
			// SceneKit multiplies a vertex color by its own alpha once more when the material has a texture.
			color = simd_make_float4(color.xyz / color.w, color.w);
		}
		const auto base = static_cast<std::uint32_t>(positions.size());
		for (const auto& [u, v] : {std::pair{-h, -h}, std::pair{h, -h}, std::pair{h, h}, std::pair{-h, h}}) {
			const Float3 p = s.position + right * (u * c - v * n) + up * (u * n + v * c);
			positions.push_back(SCNVector3Make(p.x, p.y, p.z));
			colors.push_back(color);
			if (shapes != nil) {
				// A square reads one texel of its own cell, so its edge stays the quad's.
				const float reach = s.shape == ParticleShape::Square ? 0.0f : 0.5f - static_cast<float>(kShapeMargin) / static_cast<float>(kShapeCell);
				places.push_back(CGPointMake((static_cast<float>(s.shape) + 0.5f + (u > 0 ? reach : -reach)) / static_cast<float>(kShapeCount), 0.5f + (v > 0 ? reach : -reach)));
			}
		}
		for (std::uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) {
			indices.push_back(base + i);
		}
	}
	SCNGeometrySource* vertices = [SCNGeometrySource geometrySourceWithVertices:positions.data() count:static_cast<NSInteger>(positions.size())];
	NSData* colorData = [NSData dataWithBytes:colors.data() length:colors.size() * sizeof(simd_float4)];
	SCNGeometrySource* vertexColors = [SCNGeometrySource geometrySourceWithData:colorData
	                                                                   semantic:SCNGeometrySourceSemanticColor
	                                                                vectorCount:static_cast<NSInteger>(colors.size())
	                                                            floatComponents:YES
	                                                        componentsPerVector:4
	                                                          bytesPerComponent:sizeof(float)
	                                                                 dataOffset:0
	                                                                 dataStride:sizeof(simd_float4)];
	NSData* indexData = [NSData dataWithBytes:indices.data() length:indices.size() * sizeof(std::uint32_t)];
	SCNGeometryElement* element = [SCNGeometryElement geometryElementWithData:indexData
	                                                            primitiveType:SCNGeometryPrimitiveTypeTriangles
	                                                           primitiveCount:static_cast<NSInteger>(indices.size() / 3)
	                                                            bytesPerIndex:sizeof(std::uint32_t)];
	NSArray<SCNGeometrySource*>* sources = @[vertices, vertexColors];
	if (shapes != nil) {
		sources = [sources arrayByAddingObject:[SCNGeometrySource geometrySourceWithTextureCoordinates:places.data() count:static_cast<NSInteger>(places.size())]];
	}
	SCNGeometry* geometry = [SCNGeometry geometryWithSources:sources elements:@[element]];
	geometry.firstMaterial = unlitMaterial(shapes != nil ? static_cast<id>(shapes) : NSColor.whiteColor);
	if (shapes != nil) {
		geometry.firstMaterial.diffuse.mipFilter = SCNFilterModeLinear;
	}
	SCNNode* node = [SCNNode nodeWithGeometry:geometry];
	node.renderingOrder = renderingOrder;
	return node;
}

SCNNode* lightNode(const SceneLight& light)
{
	SCNLight* l = [SCNLight light];
	switch (light.kind) {
	case LightKind::Ambient: l.type = SCNLightTypeAmbient; break;
	case LightKind::Directional: l.type = SCNLightTypeDirectional; break;
	case LightKind::Point: l.type = SCNLightTypeOmni; break;
	case LightKind::Spot: l.type = SCNLightTypeSpot; break;
	}
	l.color = [NSColor colorWithRed:light.color.r green:light.color.g blue:light.color.b alpha:1.0];
	// SceneKit's intensity is in lumens, with 1000 as its neutral value.
	l.intensity = 1000.0 * static_cast<double>(light.intensity);
	l.spotInnerAngle = light.coneAngle;
	l.spotOuterAngle = light.coneAngle + light.falloffAngle;
	SCNNode* node = [SCNNode node];
	node.light = l;
	node.transform = sceneMatrix(SceneCamera::lookAt(light.position, light.position + light.direction, 0));
	return node;
}

void writeResult(const ImageView& destination, const RectI& extent, const float* texels, std::size_t rowFloats)
{
	const RectI& b = destination.desc.bounds;
	const BitDepth depth = destination.desc.depth;
	for (int y = b.y1; y < b.y2; ++y) {
		for (int x = b.x1; x < b.x2; ++x) {
			std::uint8_t* p = destination.pixel(x, y);
			std::array<float, 4> c{0, 0, 0, 0};
			if (extent.contains(x, y)) {
				const float* t = texels + static_cast<std::size_t>(extent.y2 - 1 - y) * rowFloats + 4 * static_cast<std::size_t>(x - extent.x1);
				c = {t[0], t[1], t[2], t[3]};
			}
			if (destination.desc.components == Components::Alpha) {
				writeComponent(p, depth, 0, c[3]);
				continue;
			}
			if (destination.desc.premultiplication == Premultiplication::Unpremultiplied && c[3] > 0) {
				c[0] /= c[3];
				c[1] /= c[3];
				c[2] /= c[3];
			}
			for (std::size_t k = 0; k < componentCount(destination.desc.components); ++k) {
				writeComponent(p, depth, k, c[k]);
			}
		}
	}
}

/*! The named physics bodies' poses. */
BodyTransforms captureTransforms(SCNScene* scene)
{
	__block BodyTransforms out;
	[scene.rootNode enumerateChildNodesUsingBlock:^(SCNNode* node, BOOL*) {
		if (node.physicsBody != nil && node.name.length > 0) {
			const simd_float4x4 m = node.presentationNode.simdTransform;
			Float4x4 t;
			for (int c = 0; c < 4; ++c) {
				t.columns[c] = {m.columns[c][0], m.columns[c][1], m.columns[c][2], m.columns[c][3]};
			}
			out[std::string(node.name.UTF8String)] = t;
		}
	}];
	return out;
}

/*! The names of the scene's dynamic bodies, or none when a step's poses cannot bring the scene back:
    a particle system has no stored state, and a stored pose finds its body by a name of its own. */
std::optional<std::vector<std::string>> storableBodies(SCNScene* scene)
{
	__block bool storable = true;
	__block std::set<std::string> names;
	__block std::vector<std::string> dynamic;
	[scene.rootNode enumerateHierarchyUsingBlock:^(SCNNode* node, BOOL* stop) {
		if (node.particleSystems.count > 0) {
			storable = false;
		} else if (node.physicsBody != nil) {
			const bool moves = node.physicsBody.type == SCNPhysicsBodyTypeDynamic;
			if (node.name.length == 0) {
				storable = !moves;
			} else {
				const std::string name = node.name.UTF8String;
				storable = names.insert(name).second;
				if (moves) {
					dynamic.push_back(name);
				}
			}
		}
		*stop = !storable;
	}];
	return storable ? std::optional(dynamic) : std::nullopt;
}

/*! Places the named bodies at stored poses. The world would put each body back at its first
    update, and a replayed frame needs no simulation, so the bodies leave the scene's physics. */
void applyTransforms(SCNScene* scene, const BodyTransforms& transforms)
{
	NSMutableArray<SCNNode*>* bodies = [NSMutableArray array];
	[scene.rootNode enumerateChildNodesUsingBlock:^(SCNNode* node, BOOL*) {
		if (node.physicsBody != nil) {
			[bodies addObject:node];
		}
	}];
	for (SCNNode* node in bodies) {
		node.physicsBody = nil;
	}
	[scene.rootNode enumerateChildNodesUsingBlock:^(SCNNode* node, BOOL*) {
		if (![bodies containsObject:node] || node.name.length == 0) {
			return;
		}
		const auto found = transforms.find(std::string(node.name.UTF8String));
		if (found != transforms.end()) {
			node.transform = sceneMatrix(found->second);
		}
	}];
}

class SceneKitEngine final : public SceneEngine {
public:
	SceneKitEngine(SceneKitContent content, SceneKitPhysics physics) : content_(std::move(content)), physics_(physics) {}
	std::string name() const override { return "SceneKit"; }
	bool installSimulationStore(SimulationStore& store) override
	{
		if (!physics_.enabled) {
			return false;
		}
		store_.store(&store);
		return true;
	}
	Error render(const SceneRenderRequest& request) override;

private:
	/*! Brings the bodies to the step nearest `seconds` and returns that step's time. */
	double advance(SCNScene* scene, SCNRenderer* renderer, const SceneRenderRequest& request);

	SceneKitContent content_;
	SceneKitPhysics physics_;
	std::atomic<SimulationStore*> store_{nullptr};
	MemorySimulationStore memory_;
};

double SceneKitEngine::advance(SCNScene* scene, SCNRenderer* renderer, const SceneRenderRequest& request)
{
	const double step = physics_.timeStep > 0 ? physics_.timeStep : 1.0 / 60.0;
	const double start = request.simulationStart.value_or(physics_.startTime);
	const long target = std::max(0L, std::lround((std::max(request.time, start) - start) / step));
	std::optional<std::string> simulation = request.simulation;
	if (request.simulationStart) {
		// The steps count from the start, so another start is another simulation.
		simulation = simulation.value_or(std::string()) + "@" + std::to_string(std::bit_cast<std::uint64_t>(start));
	}
	SimulationStore* store = store_.load();
	if (store == nullptr && physics_.sessionCache) {
		store = &memory_;
	}
	const std::optional<std::vector<std::string>> bodies = store != nullptr ? storableBodies(scene) : std::nullopt;
	if (!bodies) {
		store = nullptr;
	}
	if (store != nullptr) {
		if (simulation) {
			store->invalidateIfSignatureChanged(*simulation);
		}
		const std::optional<BodyTransforms> cached = store->transformsAt(target, simulation);
		if (cached && std::all_of(bodies->begin(), bodies->end(), [&](const std::string& name) { return cached->count(name) != 0; })) {
			applyTransforms(scene, *cached);
			// A change off the main thread reaches the presentation tree at the next flush.
			[SCNTransaction flush];
			return start + static_cast<double>(target) * step;
		}
	}
	[scene.rootNode enumerateHierarchyUsingBlock:^(SCNNode* node, BOOL*) {
		for (SCNParticleSystem* system in node.particleSystems) {
			[system reset];
		}
	}];
	// The first update sets the baseline, and each later one advances the world by one step. SceneKit moves the
	// world in the first update already: by one step at any speed, and at a speed also by the time since the
	// renderer's last scene. So the baseline has a step too small to see and no speed. A baseline of zero counts
	// as none, and the next step would be lost.
	const CGFloat speed = scene.physicsWorld.speed;
	scene.physicsWorld.timeStep = 1e-9;
	scene.physicsWorld.speed = 0;
	[SCNTransaction flush];
	[renderer updateAtTime:start == 0 ? -1e-9 : start];
	scene.physicsWorld.timeStep = step;
	scene.physicsWorld.speed = speed;
	[SCNTransaction flush];
	double time = start;
	if (store != nullptr) {
		store->setTransforms(0, captureTransforms(scene), simulation);
	}
	for (long k = 1; k <= target; ++k) {
		time += step;
		[renderer updateAtTime:time];
		if (store != nullptr) {
			store->setTransforms(k, captureTransforms(scene), simulation);
		}
	}
	return time;
}

Error SceneKitEngine::render(const SceneRenderRequest& request)
{
	const ImageView& destination = request.destination;
	if (!destination.valid()) {
		return Error::make(ErrorCode::Value, "The destination has no pixels");
	}
	const bool drawsLayer = request.drawsLayer && request.source.valid();
	SceneRaster raster;
	if (Error e = prepareSceneRaster(request.scene, drawsLayer ? &request.source.desc : nullptr, {}, destination.desc, raster)) {
		destination.clear();
		return e;
	}
	Shared* s = shared();
	if (s == nullptr) {
		destination.clear();
		return Error::make(ErrorCode::MissingHostFeature, "No Metal device renders SceneKit");
	}
	@autoreleasepool {
		const RectI& extent = raster.extent;
		const SceneCamera& camera = request.scene.camera;
		const float aspect = static_cast<float>(extent.width()) * raster.squeeze / static_cast<float>(extent.height());
		for (const RectI& size : {extent, raster.drawsLayer ? raster.sourceExtent : RectI{}}) {
			if (size.width() > kMaximumTextureSide || size.height() > kMaximumTextureSide) {
				destination.clear();
				return Error::make(ErrorCode::Unsupported, "The frame is larger than a Metal texture").with("width", std::to_string(size.width())).with("height", std::to_string(size.height()));
			}
		}
		const Float4x4 metal = camera.projection(aspect);
		const float n = camera.nearPlane;
		const float f = camera.farPlane;
		Float4x4 gl;
		gl.columns[0] = {metal.columns[0].x, 0, 0, 0};
		gl.columns[1] = {0, metal.columns[1].y, 0, 0};
		gl.columns[2] = {0, 0, -(f + n) / (f - n), -1};
		gl.columns[3] = {0, 0, -2 * f * n / (f - n), 0};

		SCNScene* scene = [SCNScene scene];
		SCNCamera* sceneCamera = [SCNCamera camera];
		sceneCamera.zNear = n;
		sceneCamera.zFar = f;
		sceneCamera.projectionTransform = sceneMatrix(gl);
		SCNNode* cameraNode = [SCNNode node];
		cameraNode.camera = sceneCamera;
		cameraNode.transform = sceneMatrix(camera.cameraToWorld);
		[scene.rootNode addChildNode:cameraNode];
		for (const SceneLight& light : request.scene.lights) {
			[scene.rootNode addChildNode:lightNode(light)];
		}

		if (raster.drawsLayer) {
			id<MTLTexture> texture = sourceTexture(s->device, request.source, raster.sourceExtent);
			if (texture != nil) {
				SCNPlane* plane = [SCNPlane planeWithWidth:raster.layerWidth height:1.0];
				plane.firstMaterial = unlitMaterial(texture);
				SCNNode* planeNode = [SCNNode nodeWithGeometry:plane];
				planeNode.transform = sceneMatrix(request.scene.layerTransform);
				planeNode.renderingOrder = 0;
				[scene.rootNode addChildNode:planeNode];
			}
		}

		// Back to front, split at the layer: a sprite whose center lies beyond the plane along
		// its ray draws before the layer.
		const Float4x4 view = camera.worldToCamera();
		const Float4x4 toLayer = request.scene.layerTransform.inverse();
		const Float3 eye = raster.eyeInLayer;
		std::vector<std::size_t> visible;
		std::vector<float> depths(request.particles.size(), 0);
		for (std::size_t i = 0; i < request.particles.size(); ++i) {
			const ParticleSprite& sprite = request.particles[i];
			depths[i] = -view.transformPoint(sprite.position).z;
			if (sprite.size > 0 && depths[i] >= n && depths[i] <= f) {
				visible.push_back(i);
			}
		}
		std::stable_sort(visible.begin(), visible.end(), [&](std::size_t a, std::size_t b) { return depths[a] > depths[b]; });
		std::vector<std::size_t> behind;
		std::vector<std::size_t> front;
		for (std::size_t i : visible) {
			bool isBehind = false;
			if (raster.drawsLayer) {
				const Float3 p = toLayer.transformPoint(request.particles[i].position);
				const float run = p.z - eye.z;
				if (std::abs(run) > 1e-12f) {
					const float t = -eye.z / run;
					const Float3 hit = eye + (p - eye) * t;
					isBehind = t > 0 && t < 1 && std::abs(hit.x) <= 0.5f * raster.layerWidth && std::abs(hit.y) <= 0.5f;
				}
			}
			(isBehind ? behind : front).push_back(i);
		}
		if (SCNNode* node = quadsNode(*s, request.particles, behind, camera.cameraToWorld, -1)) {
			[scene.rootNode addChildNode:node];
		}
		if (SCNNode* node = quadsNode(*s, request.particles, front, camera.cameraToWorld, 1)) {
			[scene.rootNode addChildNode:node];
		}
		if (content_) {
			content_((__bridge void*)scene, (__bridge void*)cameraNode, request);
		}

		const auto width = static_cast<NSUInteger>(extent.width());
		const auto height = static_cast<NSUInteger>(extent.height());
		MTLTextureDescriptor* colorDescriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:width height:height mipmapped:NO];
		colorDescriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
		colorDescriptor.storageMode = MTLStorageModeShared;
		id<MTLTexture> color = [s->device newTextureWithDescriptor:colorDescriptor];
		MTLTextureDescriptor* depthDescriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:width height:height mipmapped:NO];
		depthDescriptor.usage = MTLTextureUsageRenderTarget;
		depthDescriptor.storageMode = MTLStorageModePrivate;
		id<MTLTexture> depth = [s->device newTextureWithDescriptor:depthDescriptor];
		if (color == nil || depth == nil) {
			destination.clear();
			return Error::make(ErrorCode::Memory, "The SceneKit render target could not be made");
		}
		MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
		pass.colorAttachments[0].texture = color;
		pass.colorAttachments[0].loadAction = MTLLoadActionClear;
		pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
		pass.colorAttachments[0].storeAction = MTLStoreActionStore;
		pass.depthAttachment.texture = depth;
		pass.depthAttachment.loadAction = MTLLoadActionClear;
		pass.depthAttachment.clearDepth = 1.0;
		pass.depthAttachment.storeAction = MTLStoreActionDontCare;

		SCNRenderer* renderer = borrowRenderer(*s);
		renderer.scene = scene;
		renderer.pointOfView = cameraNode;
		// The draw runs at the last simulated time, so it adds no physics step of its own.
		double drawTime = 0;
		if (physics_.enabled) {
			drawTime = advance(scene, renderer, request);
		}
		id<MTLCommandBuffer> commands = [s->queue commandBuffer];
		[renderer renderAtTime:drawTime viewport:CGRectMake(0, 0, static_cast<CGFloat>(width), static_cast<CGFloat>(height)) commandBuffer:commands passDescriptor:pass];
		[commands commit];
		[commands waitUntilCompleted];
		returnRenderer(*s, renderer);
		if (commands.status != MTLCommandBufferStatusCompleted) {
			destination.clear();
			return Error::make(ErrorCode::Render, "The SceneKit render failed on the device");
		}
		std::vector<float> texels(static_cast<std::size_t>(width) * height * 4);
		[color getBytes:texels.data() bytesPerRow:width * 4 * sizeof(float) fromRegion:MTLRegionMake2D(0, 0, width, height) mipmapLevel:0];
		writeResult(destination, extent, texels.data(), static_cast<std::size_t>(width) * 4);
	}
	return Error::none();
}

}  // namespace

std::unique_ptr<SceneEngine> makeSceneKitEngine(SceneKitContent content, SceneKitPhysics physics)
{
	return std::make_unique<SceneKitEngine>(std::move(content), physics);
}

OFXGRIP_NAMESPACE_END
