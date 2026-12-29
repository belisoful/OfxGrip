import GripKernel;

/* FxGripShader
{
    parameters: [
        { id: 1, type: "integer", name: "Spacing", key: "spacing", default: 1, minimum: 0, maximum: 10 },
        { id: 2, type: "percent", name: "Mix", key: "mix", default: 0.5, minimum: 0, maximum: 1 },
        { id: 3, type: "point", name: "Center", key: "center", x: 0.5, y: 0.5, pixelUnits: true },
        { id: 4, type: "float", name: "Radius", key: "radius", pixelUnits: true, default: 4, minimum: 0, maximum: 1000 },
        { id: 5, type: "gradient", name: "Ramp", key: "ramp" },
        { id: 6, type: "toggle", name: "Invert", key: "INVERT", constant: true, default: false },
    ],
    values: [
        { type: "float", key: "boost" },
        { type: "imageref", key: "stamp" },
    ],
    frames: [ { key: "previous", offset: -1, offsetParameter: "spacing" } ],
    placements: [ { image: "stamp", position: "center" } ],
    drawAreas: [ { center: "center", radius: "radius" } ],
}
*/

struct TrailValues
{
    float mix;
    float2 center;
    float radius;
    float boost;
};

ConstantBuffer<TrailValues> values;
ConstantBuffer<GripTile> tile;
Texture2D<float4> source;
Texture2D<float4> previous;
Texture2D<float4> ramp;
Texture2D<float4> stamp;
RWTexture2D<float4> destination;
SamplerState bilinear;

[SpecializationConstant] const bool INVERT = false;

/// The color of a texture at a pixel of the output, and nothing beyond the texture's edge.
float4 colorAt(Texture2D<float4> image, uint index, float2 imagePixel)
{
    float2 place = gripTexCoord(tile, index, imagePixel);
    return all(place >= float2(0.0)) && all(place <= float2(1.0)) ? image.SampleLevel(bilinear, place, 0) : float4(0.0);
}

// Mixes the source with an earlier frame, puts a disk in the gradient's middle color over it, and lays
// the effect's own image over the disk.
[shader("compute")]
[numthreads(8, 8, 1)]
void fxGripKernel(uint3 tid : SV_DispatchThreadID)
{
    if (!gripInsideTile(tile, tid.xy))
    {
        return;
    }
    float2 imagePixel = gripImagePixel(tile, tid.xy);
    float4 color = lerp(colorAt(source, 0, imagePixel), colorAt(previous, 1, imagePixel), values.mix);
    color.rgb = INVERT ? float3(color.a) - color.rgb : color.rgb * values.boost;
    color = lerp(color, ramp.SampleLevel(bilinear, float2(0.5, 0.5), 0), gripCircle(imagePixel, values.center, values.radius));
    float4 over = colorAt(stamp, 3, imagePixel);
    destination[tid.xy] = over + color * (1.0 - over.a);
}
