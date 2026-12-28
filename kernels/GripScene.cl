// GripScene.cl
// Copyright © 2026 Belisoful. MIT License.
//
// The OpenCL C of GripScene.slang, which describes the sprites texture.

#define kSceneDrawsLayer 1
#define kScenePremultiplySource 2
#define kSceneGraySource 4
#define kSceneUnpremultiplyOutput 8
#define kSceneAlphaOutput 16
#define kSceneSpriteRows 4096

#define kSceneSquare 0.0f
#define kSceneDisc 1.0f

__constant float2 kSceneSamples[4] = {(float2)(0.375f, 0.125f), (float2)(0.875f, 0.375f), (float2)(0.125f, 0.625f), (float2)(0.625f, 0.875f)};

float4 gripOver(float4 top, float4 under)
{
    return top + under * (1.0f - top.w);
}

/* A source texel as premultiplied RGBA. */
float4 gripSourceColor(float4 c, int flags)
{
    if ((flags & kSceneGraySource) != 0) {
        return (float4)(c.x);
    }
    if ((flags & kScenePremultiplySource) != 0) {
        return (float4)(c.xyz * c.w, c.w);
    }
    return c;
}

/* How much of a sprite's shape is at a point from its center. */
float gripShapeWeight(float shape, float halfSide, float2 at)
{
    if (shape == kSceneSquare) {
        return fabs(at.x) <= halfSide && fabs(at.y) <= halfSide ? 1.0f : 0.0f;
    }
    const float reached = dot(at, at);
    const float edge = halfSide * halfSide;
    if (!(reached < edge)) {
        return 0.0f;
    }
    if (shape == kSceneDisc) {
        return 1.0f;
    }
    const float left = 1.0f - reached / edge;
    return left * left;
}

GRIP_KERNEL(gripSceneKernel)
{
    const int2 texel = gripTexel();
    const float2 center = gripImagePixel(texel);
    const float2 corner = center - 0.5f;
    const float squeeze = grip.values.frame.x;
    const int flags = grip.values.flags;

    float4 layer = (float4)(0.0f);
    float layerDepth = 3.0e38f;
    if ((flags & kSceneDrawsLayer) != 0) {
        const float4 extent = grip.values.extent;
        const float2 ndc = (center - extent.xy) / extent.zw * 2.0f - 1.0f;
        const float3 ray = grip.values.rayPerX.xyz * ndc.x + grip.values.rayPerY.xyz * ndc.y + grip.values.rayBase.xyz;
        const float4 eye = grip.values.eye;
        const float t = fabs(ray.z) > 1e-12f ? -eye.z / ray.z : -1.0f;
        if (t >= grip.values.frame.y && t <= grip.values.frame.z) {
            const float3 hit = eye.xyz + ray * t;
            const float u = hit.x / eye.w + 0.5f;
            const float v = hit.y + 0.5f;
            if (u >= 0.0f && u <= 1.0f && v >= 0.0f && v <= 1.0f) {
                /* Each texel is premultiplied before the blend, so gripSample does not serve here. */
                const float4 e = grip.values.sourceExtent;
                const StageImage image = grip.images[source_index].image;
                const int2 size = (int2)(image.x2 - image.x1, image.y2 - image.y1);
                const float2 position = gripTexCoord(source, (float2)(e.x + u * e.z, e.y + v * e.w)) * convert_float2(size) - 0.5f;
                const float2 origin = floor(position);
                const float2 part = position - origin;
                const int2 low = clamp(convert_int2(origin), (int2)(0), size - 1);
                const int2 high = clamp(convert_int2(origin) + 1, (int2)(0), size - 1);
                const float4 a = gripSourceColor(gripLoad(source, low), flags);
                const float4 b = gripSourceColor(gripLoad(source, (int2)(high.x, low.y)), flags);
                const float4 c = gripSourceColor(gripLoad(source, (int2)(low.x, high.y)), flags);
                const float4 d = gripSourceColor(gripLoad(source, high), flags);
                layer = mix(mix(a, b, part.x), mix(c, d, part.x), part.y);
                layerDepth = t;
            }
        }
    }

    float4 accumulated = (float4)(0.0f);
    bool layerApplied = false;
    const int spriteCount = grip.values.spriteCount;
    for (int i = 0; i < spriteCount; ++i) {
        const int2 at = (int2)(3 * (i / kSceneSpriteRows), i % kSceneSpriteRows);
        const float4 placement = gripLoad(sprites, at);
        const float4 turn = gripLoad(sprites, at + (int2)(1, 0));
        if (fabs(center.x - placement.x) > turn.w / squeeze + 1.0f || fabs(center.y - placement.y) > turn.w + 1.0f) {
            continue;
        }
        float coverage = 0.0f;
        for (int k = 0; k < 4; ++k) {
            const float2 away = (corner + kSceneSamples[k] - placement.xy) * (float2)(squeeze, 1.0f);
            coverage += gripShapeWeight(turn.z, placement.z, (float2)(away.x * turn.x + away.y * turn.y, away.y * turn.x - away.x * turn.y));
        }
        if (coverage <= 0.0f) {
            continue;
        }
        if (!layerApplied && layerDepth > placement.w) {
            accumulated = gripOver(layer, accumulated);
            layerApplied = true;
        }
        accumulated = gripOver(gripLoad(sprites, at + (int2)(2, 0)) * (coverage / 4.0f), accumulated);
    }
    if (!layerApplied) {
        accumulated = gripOver(layer, accumulated);
    }
    if ((flags & kSceneAlphaOutput) != 0) {
        accumulated = (float4)(accumulated.w);
    } else if ((flags & kSceneUnpremultiplyOutput) != 0 && accumulated.w > 0.0f) {
        accumulated.xyz /= accumulated.w;
    }
    gripWrite(destination, texel, accumulated);
}
