// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/gpu/OpenCLKernelBackend.hpp>

#include <ofxgrip/core/KernelTile.hpp>
#include <ofxgrip/gpu/OpenCLBackend.hpp>

#include "OpenCLStageImages.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>

OFXGRIP_NAMESPACE_BEGIN

namespace {

using opencl::OpenCLBuffer;
using opencl::OpenCLContext;
using opencl::StageImage;

/*! The start of the kernel's `GripFrame`. The images and the uniforms follow it. */
struct FrameHead {
	float destinationBounds[4];
	float imageBounds[4];
	float pixelScale[2];
	std::int32_t windowOffset[2];  /*!< From the output frame's corner to the window's. */
};
static_assert(sizeof(FrameHead) == 48, "FrameHead must match the kernel's GripFrame");

struct FrameImage {
	StageImage image;
	GripTileMap map;
};
static_assert(sizeof(FrameImage) == 64, "FrameImage must match the kernel's GripImage");

constexpr const char* kImageSource = R"CL(
typedef struct {
    StageImage image;
    float4 u;
    float4 v;
} GripImage;
)CL";

// `sample` follows `ViewTexture` in CpuKernelBackend.cpp, so both backends read the same texels.
constexpr const char* kFunctionSource = R"CL(
float4 gripLoadImage(__global const uchar* pixels, StageImage i, int2 texel)
{
    if (i.components == 0 || texel.x < 0 || texel.y < 0 || texel.x >= i.x2 - i.x1 || texel.y >= i.y2 - i.y1) {
        return (float4)(0.0f);
    }
    __global const uchar* p = pixels + (size_t)texel.y * (size_t)i.rowBytes + (size_t)(texel.x * stagePixelBytes(i));
    float4 color = (float4)(stageRead(p, i.depth, 0), 0.0f, 0.0f, 1.0f);
    if (i.components > 1) {
        color.y = stageRead(p, i.depth, 1);
    }
    if (i.components > 2) {
        color.z = stageRead(p, i.depth, 2);
    }
    if (i.components > 3) {
        color.w = stageRead(p, i.depth, 3);
    }
    return color;
}

float gripTexelPosition(float coordinate, float extent)
{
    const float position = coordinate * extent - 0.5f;
    const float nearest = round(position);
    return clamp(fabs(position - nearest) <= extent * 0x1p-21f ? nearest : position, 0.0f, extent - 1.0f);
}

float4 gripSampleImage(__global const uchar* pixels, StageImage i, float2 coordinate)
{
    if (i.components == 0) {
        return (float4)(0.0f);
    }
    const int2 size = (int2)(i.x2 - i.x1, i.y2 - i.y1);
    const float2 at = (float2)(gripTexelPosition(coordinate.x, (float)size.x), gripTexelPosition(coordinate.y, (float)size.y));
    const int2 low = convert_int2(floor(at));
    const float2 part = at - floor(at);
    const float4 a = gripLoadImage(pixels, i, low);
    if (part.x == 0.0f && part.y == 0.0f) {
        return a;
    }
    const int2 high = min(low + 1, size - 1);
    const float4 b = gripLoadImage(pixels, i, (int2)(high.x, low.y));
    const float4 c = gripLoadImage(pixels, i, (int2)(low.x, high.y));
    const float4 d = gripLoadImage(pixels, i, high);
    const float4 bottom = a + (b - a) * part.x;
    const float4 top = c + (d - c) * part.x;
    return bottom + (top - bottom) * part.y;
}

float2 gripImageTexCoord(GripImage i, float2 imagePixel)
{
    return (float2)(dot(i.u.xy, imagePixel) + i.u.z, dot(i.v.xy, imagePixel) + i.v.z);
}

void gripWriteImage(__global uchar* pixels, StageImage i, int2 texel, float4 color)
{
    __global uchar* p = pixels + (size_t)texel.y * (size_t)i.rowBytes + (size_t)(texel.x * stagePixelBytes(i));
    if (i.components == 1) {
        stageWrite(p, i.depth, 0, color.w);
        return;
    }
    stageWrite(p, i.depth, 0, color.x);
    stageWrite(p, i.depth, 1, color.y);
    if (i.components > 2) {
        stageWrite(p, i.depth, 2, color.z);
    }
    if (i.components > 3) {
        stageWrite(p, i.depth, 3, color.w);
    }
}

float gripRect(float2 imagePixel, float2 corner, float2 oppositeCorner)
{
    const float2 low = max(imagePixel - 0.5f, min(corner, oppositeCorner));
    const float2 high = min(imagePixel + 0.5f, max(corner, oppositeCorner));
    const float2 overlap = max(high - low, (float2)(0.0f));
    return overlap.x * overlap.y;
}

float gripEllipse(float2 imagePixel, float2 center, float2 radii)
{
    const float2 r = max(radii, (float2)(1.0e-3f));
    const float2 unit = (imagePixel - center) / r;
    const float reach = length(unit);
    const float slope = length(unit / r);
    const float edge = slope > 0.0f ? reach * (reach - 1.0f) / slope : -min(r.x, r.y);
    return clamp(0.5f - edge, 0.0f, 1.0f) * clamp(2.0f * min(radii.x, radii.y), 0.0f, 1.0f);
}

float gripCircle(float2 imagePixel, float2 center, float radius)
{
    return gripEllipse(imagePixel, center, (float2)(radius));
}

#define gripTexel() ((int2)((int)get_global_id(0), (int)get_global_id(1)))
#define gripImagePixel(texel) (grip.destinationBounds.xy + convert_float2(texel) + 0.5f)
#define gripImageCoord(imagePixel) (((imagePixel) - grip.imageBounds.xy) / max(grip.imageBounds.zw - grip.imageBounds.xy, (float2)(1.0f)))
#define gripTexCoord(name, imagePixel) gripImageTexCoord(grip.images[name##_index], imagePixel)
#define gripSampleAt(name, coordinate) gripSampleImage(name##_pixels, grip.images[name##_index].image, coordinate)
#define gripSample(name, imagePixel) gripSampleAt(name, gripTexCoord(name, imagePixel))
#define gripLoad(name, texel) gripLoadImage(name##_pixels, grip.images[name##_index].image, texel)
#define gripWrite(name, texel, color) gripWriteImage(name##_pixels, grip.images[name##_index].image, (texel) + grip.windowOffset, color)
)CL";

/*! A member of the uniforms as OpenCL C declares it. */
struct UniformField {
	const KernelMember* member;
	const char* type;
	KernelScalarType scalar;
	std::size_t offset;
};

/*! The OpenCL C type of a scalar, and the type its bytes have there. */
std::pair<const char*, KernelScalarType> fieldType(KernelScalarType type) noexcept
{
	switch (type) {
	case KernelScalarType::UInt32: return {"uint", KernelScalarType::UInt32};
	case KernelScalarType::Int16: return {"short", KernelScalarType::Int16};
	case KernelScalarType::UInt16: return {"ushort", KernelScalarType::UInt16};
	case KernelScalarType::Int8: return {"char", KernelScalarType::Int8};
	case KernelScalarType::UInt8: return {"uchar", KernelScalarType::UInt8};
	case KernelScalarType::Int32:
	case KernelScalarType::Bool: return {"int", KernelScalarType::Int32};
	default: return {"float", KernelScalarType::Float32};
	}
}

std::vector<UniformField> fieldsOf(const KernelLayout& layout, std::size_t& length)
{
	std::vector<UniformField> fields;
	std::size_t end = 0;
	for (const KernelMember& member : layout.members()) {
		if (member.scalarType == KernelScalarType::None) {
			continue;
		}
		const auto [type, scalar] = fieldType(member.scalarType);
		// A vector of three takes the size and the alignment of four.
		const std::size_t size = kernelScalarSize(scalar) * (member.componentCount == 3 ? 4 : member.componentCount);
		const std::size_t offset = (end + size - 1) / size * size;
		fields.push_back({&member, type, scalar, offset});
		end = offset + size;
	}
	length = (std::max<std::size_t>(end, 4) + 15) / 16 * 16;
	return fields;
}

template <typename T>
T loadAs(const std::uint8_t* bytes) noexcept
{
	T value;
	std::memcpy(&value, bytes, sizeof value);
	return value;
}

template <typename T>
void storeAs(std::uint8_t* bytes, T value) noexcept
{
	std::memcpy(bytes, &value, sizeof value);
}

/*! Copies the uniforms from the C++ target's layout into the fields. */
void packFields(const std::vector<UniformField>& fields, const Bytes& uniforms, std::uint8_t* out)
{
	for (const UniformField& field : fields) {
		const std::size_t from = kernelScalarSize(field.member->scalarType);
		const std::size_t to = kernelScalarSize(field.scalar);
		for (unsigned i = 0; i < field.member->componentCount; ++i) {
			const std::size_t at = field.member->offset + i * from;
			if (at + from > uniforms.size()) {
				break;
			}
			const std::uint8_t* source = uniforms.data() + at;
			std::uint8_t* target = out + field.offset + i * to;
			if (field.member->scalarType == KernelScalarType::Float16) {
				storeAs(target, halfToFloat(loadAs<std::uint16_t>(source)));
			} else if (field.member->scalarType == KernelScalarType::Bool) {
				storeAs(target, static_cast<std::int32_t>(*source != 0));
			} else {
				std::memcpy(target, source, from);
			}
		}
	}
}

std::string constantText(const KernelConstantValue& constant)
{
	const std::uint8_t* bytes = constant.bytes.data();
	const auto real = [](float value) {
		char text[32];
		std::snprintf(text, sizeof text, "as_float(0x%08xu)", loadAs<std::uint32_t>(reinterpret_cast<const std::uint8_t*>(&value)));
		return std::string(text);
	};
	const auto whole = [](long long value) { return "(" + std::to_string(value) + ")"; };
	switch (constant.scalarType) {
	case KernelScalarType::Float32: return real(loadAs<float>(bytes));
	case KernelScalarType::Float16: return real(halfToFloat(loadAs<std::uint16_t>(bytes)));
	case KernelScalarType::Int32: return whole(loadAs<std::int32_t>(bytes));
	case KernelScalarType::UInt32: return "(" + std::to_string(loadAs<std::uint32_t>(bytes)) + "u)";
	case KernelScalarType::Int16: return whole(loadAs<std::int16_t>(bytes));
	case KernelScalarType::UInt16: return whole(loadAs<std::uint16_t>(bytes));
	case KernelScalarType::Int8: return whole(loadAs<std::int8_t>(bytes));
	default: return whole(bytes[0]);
	}
}

/*! A pool buffer as an image's owner. The pool belongs to the context. */
std::shared_ptr<void> ownerOf(const std::shared_ptr<OpenCLContext>& context, OpenCLBuffer buffer)
{
	auto held = std::make_shared<OpenCLBuffer>(std::move(buffer));
	return std::shared_ptr<void>(held.get(), [context, held](void*) mutable { held.reset(); });
}

}  // namespace

std::string openCLKernelHeader(const KernelLayout& layout, const std::vector<KernelConstantValue>& constants)
{
	const std::vector<KernelTexture>& textures = layout.textures();
	std::size_t length = 0;
	std::string out = opencl::kStageImageSource;
	out += kImageSource;
	out += "typedef struct {\n";
	const std::vector<UniformField> fields = fieldsOf(layout, length);
	for (const UniformField& field : fields) {
		const unsigned count = field.member->componentCount;
		out += std::string("    ") + field.type + (count > 1 ? std::to_string(count) : "") + " " + field.member->name + ";\n";
	}
	if (fields.empty()) {
		out += "    int gripNone;\n";
	}
	out += "} GripValues;\n";
	out += "typedef struct {\n    float4 destinationBounds;\n    float4 imageBounds;\n    float2 pixelScale;\n    int2 windowOffset;\n    GripImage images[" + std::to_string(textures.size()) + "];\n    GripValues values;\n} GripFrame;\n";
	out += kFunctionSource;
	std::string arguments = "GripFrame grip";
	for (std::size_t i = 0; i < textures.size(); ++i) {
		const KernelTexture& texture = textures[i];
		out += "#define " + texture.name + "_index " + std::to_string(i) + "\n";
		arguments += std::string(", __global ") + (texture.access == KernelTextureAccess::Read ? "const " : "") + "uchar* " + texture.name + "_pixels";
	}
	for (const KernelConstant& constant : layout.constants()) {
		const auto value = std::find_if(constants.begin(), constants.end(), [&](const KernelConstantValue& each) { return each.blockOffset == constant.blockOffset; });
		// The CPU backend leaves a constant the metadata does not name at zero too.
		out += "#define " + constant.name + " " + (value == constants.end() ? "0" : constantText(*value)) + "\n";
	}
	out += "#define GRIP_KERNEL(entry) __kernel void entry(" + arguments + ")\n";
	return out;
}

bool OpenCLKernelBackend::available() const noexcept
{
	return OpenCLContext::runtimeAvailable();
}

void OpenCLKernelBackend::registerWithEngine()
{
	static std::once_flag once;
	std::call_once(once, []() { KernelEngine::shared().registerBackend(std::make_unique<OpenCLKernelBackend>()); });
}

Error OpenCLKernelBackend::makeScratch(const KernelImage& like, const RectI& bounds, KernelImage& out)
{
	if (!like.isGpu() || like.gpu.api != GpuApi::OpenCL || bounds.empty()) {
		return Error::make(ErrorCode::InvalidParameter, "An OpenCL scratch image needs an OpenCL frame and bounds");
	}
	const std::shared_ptr<OpenCLContext> context = OpenCLContext::forQueue(like.gpu.queue);
	if (!context) {
		return Error::make(ErrorCode::MissingHostFeature, "The host passed no OpenCL command queue");
	}
	GpuImage image = like.gpu;
	image.desc.bounds = bounds;
	image.desc.regionOfDefinition = bounds;
	image.desc.depth = BitDepth::Float;
	image.desc.components = Components::RGBA;
	const std::size_t rowBytes = image.desc.minimumRowBytes();
	OpenCLBuffer buffer = context->scratch(rowBytes * static_cast<std::size_t>(bounds.height()));
	if (!buffer.valid()) {
		return Error::make(ErrorCode::Memory, "No OpenCL scratch buffer is available");
	}
	image.handle = buffer.handle();
	image.rowBytes = static_cast<std::ptrdiff_t>(rowBytes);
	image.needsIntermediateCopy = false;
	out = KernelImage{};
	out.connected = true;
	out.gpu = image;
	out.owner = ownerOf(context, std::move(buffer));
	return Error::none();
}

Error OpenCLKernelBackend::uploadImage(const KernelImage& like, const ImageView& pixels, KernelImage& out)
{
	if (!pixels.valid() || pixels.desc.depth != BitDepth::Float || pixels.desc.components != Components::RGBA) {
		return Error::make(ErrorCode::InvalidParameter, "An OpenCL upload needs a 32-bit float RGBA image");
	}
	if (Error e = makeScratch(like, pixels.desc.bounds, out)) {
		return e;
	}
	const RectI& bounds = pixels.desc.bounds;
	const std::size_t rowBytes = static_cast<std::size_t>(out.gpu.rowBytes);
	Bytes packed(rowBytes * static_cast<std::size_t>(bounds.height()));
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		std::memcpy(packed.data() + static_cast<std::size_t>(y - bounds.y1) * rowBytes, pixels.pixel(bounds.x1, y), rowBytes);
	}
	out.gpu.desc.premultiplication = pixels.desc.premultiplication;
	return OpenCLContext::forQueue(like.gpu.queue)->write(out.gpu.handle, 0, packed.size(), packed.data());
}

Error OpenCLKernelBackend::dispatch(const KernelDispatch& d)
{
	const KernelLayout& layout = *d.layout;
	if (layout.form() != KernelBindingForm::Block) {
		return Error::make(ErrorCode::InvalidParameter, "The OpenCL backend needs the C++ target's block layout");
	}
	const GpuImage& out = d.destination.gpu;
	if (out.api != GpuApi::OpenCL || out.handle == nullptr) {
		return Error::make(ErrorCode::InvalidParameter, "The OpenCL backend writes an OpenCL frame");
	}
	const std::shared_ptr<OpenCLContext> context = OpenCLContext::forQueue(out.queue);
	if (!context) {
		return Error::make(ErrorCode::MissingHostFeature, "The host passed no OpenCL command queue");
	}
	const RectI window = d.window.empty() ? out.desc.bounds : d.window.intersect(out.desc.bounds);
	if (window.empty()) {
		return Error::none();
	}

	const std::vector<KernelTexture>& textures = layout.textures();
	std::vector<FrameImage> images(textures.size());
	opencl::OpenCLDispatch dispatch;
	std::vector<OpenCLBuffer> copies;
	std::vector<std::optional<RectI>> bounds(layout.textureCount());
	for (std::size_t i = 0; i < textures.size(); ++i) {
		// An unconnected image is never read, and its argument still needs a buffer.
		dispatch.buffers.push_back({out.handle, static_cast<unsigned>(i + 1)});
		const bool isDestination = &textures[i] == &layout.destination();
		const KernelImage* image = &d.destination;
		if (!isDestination) {
			const auto bound = std::find_if(d.plan->textures.begin(), d.plan->textures.end(), [&](const KernelBindingPlan::Texture& each) { return each.name == textures[i].name; });
			image = bound == d.plan->textures.end() ? nullptr : kernelImageFor(d, *bound);
		}
		if (image == nullptr || !image->connected) {
			continue;
		}
		if (Error e = opencl::describeStageImage(*image, images[i].image)) {
			return e.with("texture", textures[i].name);
		}
		void* handle = image->gpu.handle;
		if (!isDestination && image->gpu.needsIntermediateCopy) {
			const std::size_t length = static_cast<std::size_t>(image->gpu.rowBytes) * static_cast<std::size_t>(image->gpu.desc.bounds.height());
			OpenCLBuffer copy = context->scratch(length);
			if (!copy.valid()) {
				return Error::make(ErrorCode::Memory, "No OpenCL scratch buffer is available");
			}
			if (Error e = context->copy(handle, 0, copy.handle(), 0, length)) {
				return e;
			}
			handle = copy.handle();
			copies.push_back(std::move(copy));
		}
		dispatch.buffers.back().handle = handle;
		bounds[textures[i].mapIndex] = isDestination ? window : image->gpu.desc.bounds;
	}

	const GripTile tile = makeKernelTile(d, window, bounds);
	for (std::size_t i = 0; i < textures.size() && i < kGripTextureMapLimit; ++i) {
		images[i].map = tile.textures[textures[i].mapIndex];
	}
	FrameHead head{};
	std::copy(std::begin(tile.destinationBounds), std::end(tile.destinationBounds), head.destinationBounds);
	std::copy(std::begin(tile.imageBounds), std::end(tile.imageBounds), head.imageBounds);
	std::copy(std::begin(tile.pixelScale), std::end(tile.pixelScale), head.pixelScale);
	head.windowOffset[0] = window.x1 - out.desc.bounds.x1;
	head.windowOffset[1] = window.y1 - out.desc.bounds.y1;
	std::size_t valuesLength = 0;
	const std::vector<UniformField> fields = fieldsOf(layout, valuesLength);
	Bytes frame(sizeof head + images.size() * sizeof(FrameImage) + valuesLength, 0);
	std::memcpy(frame.data(), &head, sizeof head);
	std::memcpy(frame.data() + sizeof head, images.data(), images.size() * sizeof(FrameImage));
	packFields(fields, d.uniforms, frame.data() + sizeof head + images.size() * sizeof(FrameImage));
	dispatch.bytes = {{frame.data(), frame.size(), 0}};
	dispatch.globalSize[0] = static_cast<std::size_t>(window.width());
	dispatch.globalSize[1] = static_cast<std::size_t>(window.height());

	const std::string name = d.cacheKey.empty() ? "kernel" : d.cacheKey;
	const std::string source = openCLKernelHeader(layout, d.constants) + "#line 1 \"" + name + ".cl\"\n" + d.implementation->source;
	const std::string program = "ofxgrip.kernel." + name + "." + std::to_string(std::hash<std::string>{}(source));
	if (Error e = context->kernel(program, source, d.implementation->entryPoint, dispatch.kernel)) {
		return e;
	}
	return context->enqueue(dispatch);
}

OFXGRIP_NAMESPACE_END
