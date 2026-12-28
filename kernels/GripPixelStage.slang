// GripPixelStage.slang
// Copyright © 2026 Belisoful. MIT License.
//
// The per-pixel stage the blocks of a native effect run on a GPU frame (gpu/PixelStage.hpp). The
// CPU and OpenCL paths compute the same values. The operation numbers are the values of
// PixelOperation. A sample outside an image reads zero, so a mask smaller than the frame masks
// what it does not cover.
import GripKernel;

/* FxGripShader
{
    parameters: [
        { id: 1, type: "rgba", name: "Channels", key: "channels" },
        { id: 2, type: "float", name: "Mix", key: "mix" },
        { id: 3, type: "integer", name: "Operation", key: "operation" },
        { id: 4, type: "integer", name: "Masked", key: "masked" },
        { id: 5, type: "integer", name: "Invert Mask", key: "invertMask" },
        { id: 6, type: "integer", name: "Image Alpha", key: "imageAlpha" },
        { id: 7, type: "integer", name: "Original Alpha", key: "originalAlpha" },
        { id: 8, type: "integer", name: "Mask Alpha", key: "maskAlpha" },
    ],
}
*/

struct GripStageUniforms
{
    float4 channels;
    float mix;
    int operation;
    int masked;
    int invertMask;
    int imageAlpha;
    int originalAlpha;
    int maskAlpha;
};

ConstantBuffer<GripStageUniforms> uniforms;
ConstantBuffer<GripTile> tile;
Texture2D<float4> image;
Texture2D<float4> original;
Texture2D<float4> mask;
RWTexture2D<float4> destination;
SamplerState bilinear;

/// A texel as RGBA. A one-component image holds its value in the red channel.
float4 gripStageTexel(Texture2D<float4> texture, float2 uv, int alphaOnly)
{
    if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0)
    {
        return float4(0.0);
    }
    float4 texel = texture.SampleLevel(bilinear, uv, 0);
    return alphaOnly != 0 ? float4(0.0, 0.0, 0.0, texel.r) : texel;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void gripPixelStage(uint3 tid : SV_DispatchThreadID)
{
    if (!gripInsideTile(tile, tid.xy))
    {
        return;
    }
    float2 imagePixel = gripImagePixel(tile, tid.xy);
    float4 color = gripStageTexel(image, gripTexCoord(tile, 0, imagePixel), uniforms.imageAlpha);
    if (uniforms.operation == 1)
    {
        color.rgb *= color.a;
    }
    else if (uniforms.operation == 2)
    {
        color.rgb = color.a > 0.0 ? color.rgb / color.a : color.rgb;
    }
    else if (uniforms.operation >= 3)
    {
        float4 before = gripStageTexel(original, gripTexCoord(tile, 1, imagePixel), uniforms.originalAlpha);
        float amount = uniforms.mix;
        if (uniforms.masked != 0)
        {
            float cover = clamp(gripStageTexel(mask, gripTexCoord(tile, 2, imagePixel), uniforms.maskAlpha).a, 0.0, 1.0);
            amount *= uniforms.invertMask != 0 ? 1.0 - cover : cover;
        }
        if (uniforms.operation == 3)
        {
            // Exact at both ends, where a pixel that is not finite would spoil the mix.
            float4 weight = amount * uniforms.channels;
            float4 mixed = before + (color - before) * weight;
            color = select(weight == 0.0, before, select(weight == 1.0, color, mixed));
        }
        else
        {
            color = color * amount + before * (1.0 - color.a * amount);
        }
    }
    // An overlay may have another layout than the frame under it.
    int alphaOnly = uniforms.operation == 4 ? uniforms.originalAlpha : uniforms.imageAlpha;
    destination[tid.xy] = alphaOnly != 0 ? float4(color.a) : color;
}
