import GripKernel;

/* FxGripShader
{
    parameters: [
        { id: 1, type: "point", name: "Center", key: "center" },
        { id: 2, type: "point", name: "Radii", key: "radii" },
    ],
}
*/

struct ShapeValues
{
    float2 center;
    float2 radii;
};

ConstantBuffer<ShapeValues> values;
ConstantBuffer<GripTile> tile;
RWTexture2D<float4> destination;

// Writes the coverage of a rectangle, a circle, and an ellipse, so a test reads the module's shape
// functions back as pixels.
[shader("compute")]
[numthreads(8, 8, 1)]
void fxGripKernel(uint3 tid : SV_DispatchThreadID)
{
    if (!gripInsideTile(tile, tid.xy))
    {
        return;
    }
    float2 imagePixel = gripImagePixel(tile, tid.xy);
    destination[tid.xy] = float4(gripRect(imagePixel, values.center, values.radii),
                                 gripCircle(imagePixel, values.center, values.radii.y),
                                 gripEllipse(imagePixel, values.center, values.radii), 1.0);
}
