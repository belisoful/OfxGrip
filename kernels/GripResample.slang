// GripResample.slang
// Copyright © 2026 Belisoful. MIT License.
//
// The resampling stage of a native transform effect (gpu/ResampleStage.hpp). The OpenCL path
// computes the same values. The matrix maps a destination pixel to a pixel of the image. A sample
// outside the image reads zero, so the image's edge is as soft as the filter. The filter numbers are
// the values of ResampleFilter.
import GripKernel;

/* FxGripShader
{
    parameters: [
        { id: 1, type: "rgba", name: "Row 0", key: "row0" },
        { id: 2, type: "rgba", name: "Row 1", key: "row1" },
        { id: 3, type: "rgba", name: "Row 2", key: "row2" },
        { id: 4, type: "rgba", name: "Bounds", key: "bounds" },
        { id: 5, type: "integer", name: "Filter", key: "filterMode" },
        { id: 6, type: "integer", name: "Grid", key: "grid" },
        { id: 7, type: "integer", name: "Image Alpha", key: "imageAlpha" },
    ],
}
*/

struct GripResampleUniforms
{
    float4 row0;
    float4 row1;
    float4 row2;
    float4 bounds;
    int filterMode;
    int grid;
    int imageAlpha;
};

ConstantBuffer<GripResampleUniforms> uniforms;
ConstantBuffer<GripTile> tile;
Texture2D<float4> image;
RWTexture2D<float4> destination;
SamplerState bilinear;

/// The texel whose lower left corner is `cell`. Sampled at its center, where a filter has no effect.
float4 gripResampleTexel(float2 cell)
{
    if (cell.x < uniforms.bounds.x || cell.y < uniforms.bounds.y || cell.x >= uniforms.bounds.z || cell.y >= uniforms.bounds.w)
    {
        return float4(0.0);
    }
    return image.SampleLevel(bilinear, gripTexCoord(tile, 0, cell + 0.5), 0);
}

/// The Catmull-Rom weights of the four texels around a position `t` past the second.
float4 gripCubicWeights(float t)
{
    float t2 = t * t;
    float t3 = t2 * t;
    return float4(-0.5 * t3 + t2 - 0.5 * t, 1.5 * t3 - 2.5 * t2 + 1.0, -1.5 * t3 + 2.0 * t2 + 0.5 * t, 0.5 * t3 - 0.5 * t2);
}

float4 gripResampleAt(float2 position)
{
    if (uniforms.filterMode == 0)
    {
        return gripResampleTexel(floor(position));
    }
    float2 base = floor(position - 0.5);
    float2 t = position - 0.5 - base;
    if (uniforms.filterMode == 1)
    {
        float4 low = lerp(gripResampleTexel(base), gripResampleTexel(base + float2(1.0, 0.0)), t.x);
        float4 high = lerp(gripResampleTexel(base + float2(0.0, 1.0)), gripResampleTexel(base + float2(1.0, 1.0)), t.x);
        return lerp(low, high, t.y);
    }
    float4 wx = gripCubicWeights(t.x);
    float4 wy = gripCubicWeights(t.y);
    float4 sum = float4(0.0);
    for (int j = 0; j < 4; ++j)
    {
        for (int i = 0; i < 4; ++i)
        {
            sum += gripResampleTexel(base + float2(float(i) - 1.0, float(j) - 1.0)) * (wx[i] * wy[j]);
        }
    }
    return sum;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void gripResample(uint3 tid : SV_DispatchThreadID)
{
    if (!gripInsideTile(tile, tid.xy))
    {
        return;
    }
    float2 imagePixel = gripImagePixel(tile, tid.xy);
    float step = 1.0 / float(uniforms.grid);
    float4 sum = float4(0.0);
    for (int j = 0; j < uniforms.grid; ++j)
    {
        for (int i = 0; i < uniforms.grid; ++i)
        {
            float3 p = float3(imagePixel + (float2(float(i), float(j)) + 0.5) * step - 0.5, 1.0);
            float w = dot(uniforms.row2.xyz, p);
            if (w > 0.0)
            {
                sum += gripResampleAt(float2(dot(uniforms.row0.xyz, p), dot(uniforms.row1.xyz, p)) / w);
            }
        }
    }
    sum *= step * step;
    destination[tid.xy] = uniforms.imageAlpha != 0 ? float4(sum.r) : sum;
}
