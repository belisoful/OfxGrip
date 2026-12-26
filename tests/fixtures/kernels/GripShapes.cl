// The OpenCL C of GripShapes.slang.
GRIP_KERNEL(fxGripKernel)
{
    const int2 texel = gripTexel();
    const float2 imagePixel = gripImagePixel(texel);
    const float2 center = grip.values.center;
    const float2 radii = grip.values.radii;
    gripWrite(destination, texel, (float4)(gripRect(imagePixel, center, radii), gripCircle(imagePixel, center, radii.y), gripEllipse(imagePixel, center, radii), 1.0f));
}
