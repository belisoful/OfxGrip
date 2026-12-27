import GripKernel;

/* FxGripShader
{
    parameters: [
        { id: 1, type: "float", name: "Radius", key: "radius", pixelUnits: true, default: 10 },
        { id: 2, type: "float", name: "Edge", key: "edge", default: 0.2 },
        { id: 3, type: "float", name: "Curve", key: "curve", default: 1 },
        { id: 4, type: "toggle", name: "Has Matte", key: "hasMatte" },
    ],
}
*/

struct SoftenValues
{
    float radius;
    float edge;
    float curve;
    bool hasMatte;
};

ConstantBuffer<SoftenValues> values;
ConstantBuffer<GripTile> tile;
Texture2D<float4> source;
Texture2D<float4> matte;
RWTexture2D<float4> destination;

// Taps along the radius. The disk holds 49 of the 81 places of the grid.
static const int kRings = 4;

/// The texel of a texture at a pixel of the destination. It can lie outside the texture.
int2 texelAt(Texture2D<float4> image, uint index, float2 imagePixel)
{
    uint width, height;
    image.GetDimensions(width, height);
    return int2(floor(gripTexCoord(tile, index, imagePixel) * float2(width, height)));
}

/// A texel with its color multiplied by alpha, and nothing outside the texture.
float4 texel(Texture2D<float4> image, int2 at)
{
    uint width, height;
    image.GetDimensions(width, height);
    if (any(at < int2(0)) || at.x >= int(width) || at.y >= int(height))
    {
        return float4(0.0);
    }
    float4 color = image.Load(int3(at, 0));
    return float4(color.rgb * color.a, color.a);
}

// Averages a disk of texels. The weight falls from 1 at the center to `edge` at the rim. The taps lie
// on whole texels, so no filter mixes the color of a pixel without alpha into the result.
[shader("compute")]
[numthreads(8, 8, 1)]
void fxGripKernel(uint3 tid : SV_DispatchThreadID)
{
    if (!gripInsideTile(tile, tid.xy))
    {
        return;
    }
    float2 imagePixel = gripImagePixel(tile, tid.xy);
    int2 center = texelAt(source, 0, imagePixel);
    float4 sum = float4(0.0);
    float total = 0.0;
    // The radius is in the pixels of a row. A field, or a frame with rows left out, has fewer rows.
    float2 reachOfRing = float2(1.0, tile.pixelScale.y / tile.pixelScale.x) * (values.radius / float(kRings));
    for (int y = -kRings; y <= kRings; y++)
    {
        for (int x = -kRings; x <= kRings; x++)
        {
            int reach = x * x + y * y;
            if (reach > kRings * kRings)
            {
                continue;
            }
            // Rounded away from the center on both sides, so the rows can run up or down in a texture.
            float2 place = float2(x, y) * reachOfRing;
            float2 offset = sign(place) * floor(abs(place) + 0.5);
            float distance = sqrt(float(reach)) / float(kRings);
            float weight = lerp(1.0, values.edge, pow(distance, values.curve));
            sum += texel(source, center + int2(offset)) * weight;
            total += weight;
        }
    }
    float4 soft = sum / total;
    if (values.hasMatte)
    {
        soft = lerp(texel(source, center), soft, texel(matte, texelAt(matte, 1, imagePixel)).a);
    }
    destination[tid.xy] = soft.a > 0.0 ? float4(soft.rgb / soft.a, soft.a) : float4(0.0);
}
