// GripScene.slang
// Copyright © 2026 Belisoful. MIT License.
//
// The kernel renderer of the Space scene: the source layer as a plane in 3D, and camera-facing
// particles, composited back to front per pixel. It draws what CpuSceneEngine draws
// (core/SceneEngine.cpp) from the same SceneRaster. The CPU places and sorts the sprites, and
// the sprites texture carries them, three texels per sprite:
//   texel 0 → (center x, center y, half side, depth)
//   texel 1 → (cosine, sine, shape, reach), where reach = half side × √2
//   texel 2 → the premultiplied color
// Sprite i sits at column 3 × (i / kSceneSpriteRows), row i % kSceneSpriteRows.
// GripScene.cl is this kernel in OpenCL C.
import GripKernel;

/* FxGripShader
{
    parameters: [
        { id: 1, type: "rgba", name: "Extent", key: "extent" },
        { id: 2, type: "rgba", name: "Frame", key: "frame" },
        { id: 3, type: "rgba", name: "Eye", key: "eye" },
        { id: 4, type: "rgba", name: "Ray Per X", key: "rayPerX" },
        { id: 5, type: "rgba", name: "Ray Per Y", key: "rayPerY" },
        { id: 6, type: "rgba", name: "Ray Base", key: "rayBase" },
        { id: 7, type: "rgba", name: "Source Extent", key: "sourceExtent" },
        { id: 8, type: "integer", name: "Sprite Count", key: "spriteCount" },
        { id: 9, type: "integer", name: "Flags", key: "flags" },
        { id: 10, type: "imageref", name: "Sprites", key: "sprites" },
    ],
}
*/

/// - extent → the destination's extent as (x, y, width, height).
/// - frame → (squeeze, near plane, far plane, 0).
/// - eye → the camera in the layer's space, and the layer's width in w.
/// - rayPerX, rayPerY, rayBase → a pixel's ray in the layer's space, linear in its NDC.
/// - sourceExtent → the source's extent as (x, y, width, height).
struct GripSceneUniforms
{
    float4 extent;
    float4 frame;
    float4 eye;
    float4 rayPerX;
    float4 rayPerY;
    float4 rayBase;
    float4 sourceExtent;
    int spriteCount;
    int flags;
};

ConstantBuffer<GripSceneUniforms> uniforms;
ConstantBuffer<GripTile> tile;
Texture2D<float4> source;
Texture2D<float4> sprites;
RWTexture2D<float4> destination;
SamplerState bilinear;

static const int kSceneDrawsLayer = 1;
static const int kScenePremultiplySource = 2;
static const int kSceneGraySource = 4;
static const int kSceneUnpremultiplyOutput = 8;
static const int kSceneAlphaOutput = 16;
static const int kSceneSpriteRows = 4096;

// The values of ParticleShape.
static const float kSceneSquare = 0.0;
static const float kSceneDisc = 1.0;

float4 gripOver(float4 top, float4 under)
{
    return top + under * (1.0 - top.a);
}

/// One source texel as premultiplied RGBA, the edge texel held outside the texture.
float4 gripSourceTexel(int2 texel, int2 size)
{
    float4 c = source.Load(int3(clamp(texel, int2(0, 0), size - int2(1, 1)), 0));
    if ((uniforms.flags & kSceneGraySource) != 0)
    {
        return float4(c.r, c.r, c.r, c.r);
    }
    if ((uniforms.flags & kScenePremultiplySource) != 0)
    {
        return float4(c.rgb * c.a, c.a);
    }
    return c;
}

/// The source at a point in pixel space, bilinear between premultiplied texels.
float4 gripSampleSource(float2 point)
{
    uint width;
    uint height;
    source.GetDimensions(width, height);
    int2 size = int2(int(width), int(height));
    float2 position = gripTexCoord(tile, 0, point) * float2(size) - 0.5;
    float2 origin = floor(position);
    float2 t = position - origin;
    int2 o = int2(origin);
    float4 a = gripSourceTexel(o, size);
    float4 b = gripSourceTexel(o + int2(1, 0), size);
    float4 c = gripSourceTexel(o + int2(0, 1), size);
    float4 d = gripSourceTexel(o + int2(1, 1), size);
    return lerp(lerp(a, b, t.x), lerp(c, d, t.x), t.y);
}

/// How much of a sprite's shape is at a point from its center.
float gripShapeWeight(float shape, float halfSide, float2 at)
{
    if (shape == kSceneSquare)
    {
        return abs(at.x) <= halfSide && abs(at.y) <= halfSide ? 1.0 : 0.0;
    }
    float reached = dot(at, at);
    float edge = halfSide * halfSide;
    if (!(reached < edge))
    {
        return 0.0;
    }
    if (shape == kSceneDisc)
    {
        return 1.0;
    }
    float left = 1.0 - reached / edge;
    return left * left;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void gripSceneKernel(uint3 tid : SV_DispatchThreadID)
{
    if (!gripInsideTile(tile, tid.xy))
    {
        return;
    }
    float2 center = gripImagePixel(tile, tid.xy);
    float2 corner = center - 0.5;
    float squeeze = uniforms.frame.x;
    float nearPlane = uniforms.frame.y;
    float farPlane = uniforms.frame.z;

    float4 layer = float4(0.0);
    float layerDepth = 3.0e38;
    if ((uniforms.flags & kSceneDrawsLayer) != 0)
    {
        float ndcX = (center.x - uniforms.extent.x) / uniforms.extent.z * 2.0 - 1.0;
        float ndcY = (center.y - uniforms.extent.y) / uniforms.extent.w * 2.0 - 1.0;
        float3 ray = uniforms.rayPerX.xyz * ndcX + uniforms.rayPerY.xyz * ndcY + uniforms.rayBase.xyz;
        if (abs(ray.z) > 1e-12)
        {
            float t = -uniforms.eye.z / ray.z;
            if (t >= nearPlane && t <= farPlane)
            {
                float3 hit = uniforms.eye.xyz + ray * t;
                float u = hit.x / uniforms.eye.w + 0.5;
                float v = hit.y + 0.5;
                if (u >= 0.0 && u <= 1.0 && v >= 0.0 && v <= 1.0)
                {
                    float4 e = uniforms.sourceExtent;
                    layer = gripSampleSource(float2(e.x + u * e.z, e.y + v * e.w));
                    layerDepth = t;
                }
            }
        }
    }

    float4 accumulated = float4(0.0);
    bool layerApplied = false;
    float2 samples[4] = { float2(0.375, 0.125), float2(0.875, 0.375), float2(0.125, 0.625), float2(0.625, 0.875) };
    for (int i = 0; i < uniforms.spriteCount; ++i)
    {
        int2 at = int2(3 * (i / kSceneSpriteRows), i % kSceneSpriteRows);
        float4 placement = sprites.Load(int3(at, 0));
        float4 turn = sprites.Load(int3(at.x + 1, at.y, 0));
        if (abs(center.x - placement.x) > turn.w / squeeze + 1.0 || abs(center.y - placement.y) > turn.w + 1.0)
        {
            continue;
        }
        float coverage = 0.0;
        for (int k = 0; k < 4; ++k)
        {
            float dx = (corner.x + samples[k].x - placement.x) * squeeze;
            float dy = corner.y + samples[k].y - placement.y;
            float lx = dx * turn.x + dy * turn.y;
            float ly = dy * turn.x - dx * turn.y;
            coverage += gripShapeWeight(turn.z, placement.z, float2(lx, ly));
        }
        if (coverage <= 0.0)
        {
            continue;
        }
        if (!layerApplied && layerDepth > placement.w)
        {
            accumulated = gripOver(layer, accumulated);
            layerApplied = true;
        }
        float4 color = sprites.Load(int3(at.x + 2, at.y, 0));
        accumulated = gripOver(color * (coverage / 4.0), accumulated);
    }
    if (!layerApplied)
    {
        accumulated = gripOver(layer, accumulated);
    }
    if ((uniforms.flags & kSceneAlphaOutput) != 0)
    {
        accumulated = float4(accumulated.a);
    }
    else if ((uniforms.flags & kSceneUnpremultiplyOutput) != 0 && accumulated.a > 0.0)
    {
        accumulated = float4(accumulated.rgb / accumulated.a, accumulated.a);
    }
    destination[tid.xy] = accumulated;
}
