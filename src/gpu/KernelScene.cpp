// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/gpu/KernelScene.hpp>

#include <ofxgrip/core/KernelMetadata.hpp>
#include <ofxgrip/gpu/KernelCpu.hpp>

#include <map>
#include <memory>

OFXGRIP_DECLARE_KERNEL(GripScene);

OFXGRIP_NAMESPACE_BEGIN

namespace {

// The identifiers of the kernel's metadata block.
constexpr ParameterId kExtent = 1;
constexpr ParameterId kFrame = 2;
constexpr ParameterId kEye = 3;
constexpr ParameterId kRayPerX = 4;
constexpr ParameterId kRayPerY = 5;
constexpr ParameterId kRayBase = 6;
constexpr ParameterId kSourceExtent = 7;
constexpr ParameterId kSpriteCount = 8;
constexpr ParameterId kFlags = 9;
constexpr ParameterId kSprites = 10;

// The kernel's flags.
constexpr int kDrawsLayer = 1;
constexpr int kPremultiplySource = 2;
constexpr int kGraySource = 4;
constexpr int kUnpremultiplyOutput = 8;
constexpr int kAlphaOutput = 16;

struct Build {
	const KernelImplementation* implementation{nullptr};
	KernelLayout layout;
	KernelBindingPlan plan;
};

struct Table {
	KernelCatalog catalog;
	std::map<GpuApi, Build> builds;
};

const Table& table()
{
	static const Table* built = []() {
		auto* out = new Table;
		out->catalog.add(kernelRecordFor(OFXGRIP_KERNEL(GripScene)));
		const KernelRecord* record = out->catalog.find(kSceneKernelName);
		KernelMetadata metadata;
		if (record == nullptr || KernelMetadata::scan(record->slangSource, metadata)) {
			return out;
		}
		for (GpuApi api : {GpuApi::None, GpuApi::Metal, GpuApi::Cuda, GpuApi::Vulkan}) {
			const KernelImplementation* implementation = out->catalog.resolve(kSceneKernelName, api, {}, currentOsName());
			if (implementation == nullptr) {
				continue;
			}
			Build build;
			build.implementation = implementation;
			if (KernelLayout::parse(implementation->layoutJson, build.layout) || KernelBindingPlan::resolve(build.layout, metadata, build.plan)) {
				continue;
			}
			out->builds.emplace(api, std::move(build));
		}
		return out;
	}();
	return *built;
}

const Build* buildFor(GpuApi api)
{
	const Table& t = table();
	auto it = t.builds.find(api);
	return it == t.builds.end() ? nullptr : &it->second;
}

Value rect(const RectI& r)
{
	return Value(RGBA{static_cast<double>(r.x1), static_cast<double>(r.y1), static_cast<double>(r.width()), static_cast<double>(r.height())});
}

Value vector(Float3 v, float w)
{
	return Value(RGBA{v.x, v.y, v.z, w});
}

// The sprites as the kernel reads them: three float texels each, in columns of kSceneSpriteRows.
std::shared_ptr<ImageBuffer> spriteTexture(const std::vector<PlacedSprite>& sprites, float squeeze)
{
	const int count = static_cast<int>(sprites.size());
	const int columns = std::max(1, (count + kSceneSpriteRows - 1) / kSceneSpriteRows);
	const int rows = std::max(1, std::min(count, kSceneSpriteRows));
	ImageDesc desc;
	desc.bounds = {0, 0, 3 * columns, rows};
	desc.regionOfDefinition = desc.bounds;
	desc.depth = BitDepth::Float;
	desc.components = Components::RGBA;
	auto buffer = std::make_shared<ImageBuffer>(desc);
	const ImageView view = buffer->view();
	const auto put = [&](int x, int y, float a, float b, float c, float d) {
		auto* p = reinterpret_cast<float*>(view.pixel(x, y));
		p[0] = a;
		p[1] = b;
		p[2] = c;
		p[3] = d;
	};
	for (int i = 0; i < count; ++i) {
		const PlacedSprite& s = sprites[static_cast<std::size_t>(i)];
		const int x = 3 * (i / kSceneSpriteRows);
		const int y = i % kSceneSpriteRows;
		const float reach = s.half * 1.41421356f;
		put(x, y, s.centerX, s.centerY, s.half, s.depth);
		put(x + 1, y, s.cosine, s.sine, reach / squeeze, reach);
		put(x + 2, y, s.color.x, s.color.y, s.color.z, s.color.w);
	}
	return buffer;
}

GpuApi apiOf(const KernelSceneRequest& request) noexcept
{
	return request.destination.isGpu() ? request.destination.gpu.api : request.accelerator;
}

}  // namespace

bool hasSceneKernelBuild(GpuApi api) noexcept
{
	return buildFor(api) != nullptr;
}

const KernelImplementation* sceneKernelImplementation(GpuApi api) noexcept
{
	const Build* build = buildFor(api);
	return build == nullptr ? nullptr : build->implementation;
}

Error renderSceneKernel(const KernelSceneRequest& request)
{
	const GpuApi api = apiOf(request);
	const Build* build = buildFor(api);
	if (build == nullptr) {
		return Error::make(ErrorCode::MissingHostFeature, "The scene kernel has no build for the backend").with("api", std::string(toString(api)));
	}
	const ImageDesc& destination = request.destination.desc();
	const bool drawsLayer = request.drawsLayer && request.source.connected;
	SceneRaster raster;
	if (Error e = prepareSceneRaster(request.scene, drawsLayer ? &request.source.desc() : nullptr, request.particles, destination, raster)) {
		return e;
	}

	int flags = 0;
	if (raster.drawsLayer) {
		flags |= kDrawsLayer;
		const ImageDesc& source = request.source.desc();
		if (source.components == Components::Alpha) {
			flags |= kGraySource;
		} else if (source.components == Components::RGBA && source.premultiplication == Premultiplication::Unpremultiplied) {
			flags |= kPremultiplySource;
		}
	}
	if (destination.components == Components::Alpha) {
		flags |= kAlphaOutput;
	} else if (destination.premultiplication == Premultiplication::Unpremultiplied) {
		flags |= kUnpremultiplyOutput;
	}

	KernelValueMap values;
	values[kExtent] = rect(raster.extent);
	values[kFrame] = Value(RGBA{raster.squeeze, raster.nearPlane, raster.farPlane, 0.0});
	values[kEye] = vector(raster.eyeInLayer, raster.layerWidth);
	values[kRayPerX] = vector(raster.rayPerX, 0);
	values[kRayPerY] = vector(raster.rayPerY, 0);
	values[kRayBase] = vector(raster.rayBase, 0);
	values[kSourceExtent] = rect(raster.sourceExtent);
	values[kSpriteCount] = Value(static_cast<int>(raster.sprites.size()));
	values[kFlags] = Value(flags);

	const std::shared_ptr<ImageBuffer> sprites = spriteTexture(raster.sprites, raster.squeeze);
	KernelImage spriteImage;
	spriteImage.connected = true;
	spriteImage.cpu = sprites->view();
	spriteImage.owner = sprites;
	spriteImage.colorManaged = false;

	KernelDispatch dispatch;
	dispatch.layout = &build->layout;
	dispatch.implementation = build->implementation;
	dispatch.plan = &build->plan;
	dispatch.cacheKey = kSceneKernelName;
	dispatch.uniforms = packKernelUniforms(build->layout, build->plan, values, 1.0);
	dispatch.constants = packKernelConstants(build->plan, values, 1.0);
	dispatch.window = request.window.empty() ? destination.bounds : request.window;
	dispatch.destination = request.destination;
	dispatch.accelerator = request.accelerator;
	dispatch.sources = {raster.drawsLayer ? request.source : KernelImage{}};
	dispatch.keyedImages[kSprites] = std::move(spriteImage);
	dispatch.threading = request.threading;
	dispatch.abort = request.abort;
	return KernelEngine::shared().run(dispatch);
}

Error KernelSceneEngine::render(const SceneRenderRequest& request)
{
	if (!request.destination.valid()) {
		return Error::make(ErrorCode::Value, "The destination has no pixels");
	}
	KernelSceneRequest kernel;
	kernel.scene = request.scene;
	kernel.drawsLayer = request.drawsLayer;
	if (request.source.valid()) {
		kernel.source.connected = true;
		kernel.source.cpu = request.source;
	}
	kernel.particles = request.particles;
	kernel.destination.connected = true;
	kernel.destination.cpu = request.destination;
	kernel.accelerator = accelerator_;
	kernel.threading = threading_;
	Error e = renderSceneKernel(kernel);
	if (e) {
		request.destination.clear();
	}
	return e;
}

OFXGRIP_NAMESPACE_END
