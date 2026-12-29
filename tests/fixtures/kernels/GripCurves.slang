// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Shows which row of a curves texture belongs to which curve. The neutral curves differ at a quarter of
// the width: the first one is 0.25 there, and the second one 0.5.
import GripKernel;

/* FxGripShader
{
    parameters: [
        { id: 1, type: "curves", name: "Curves", key: "curves",
          curves: [ { key: "tone", label: "Tone", role: "remap" }, { key: "hue", label: "Hue", role: "shift", domain: "circular" } ] },
    ],
}
*/

ConstantBuffer<GripTile> tile;
Texture2D<float4> source;
Texture2D<float4> curves;
RWTexture2D<float4> destination;
SamplerState bilinear;

[shader("compute")]
[numthreads(8, 8, 1)]
void fxGripKernel(uint3 tid : SV_DispatchThreadID)
{
    if (!gripInsideTile(tile, tid.xy))
    {
        return;
    }
    float blue = source.SampleLevel(bilinear, gripTexCoord(tile, 0, gripImagePixel(tile, tid.xy)), 0).b;
    destination[tid.xy] = float4(curves.SampleLevel(bilinear, float2(0.25, 0.25), 0).r, curves.SampleLevel(bilinear, float2(0.25, 0.75), 0).r, blue, 1.0);
}
