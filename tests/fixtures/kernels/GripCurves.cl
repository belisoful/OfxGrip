// The OpenCL C of GripCurves.slang.
GRIP_KERNEL(fxGripKernel)
{
    const int2 texel = gripTexel();
    const float blue = gripSample(source, gripImagePixel(texel)).z;
    gripWrite(destination, texel, (float4)(gripSampleAt(curves, (float2)(0.25f, 0.25f)).x, gripSampleAt(curves, (float2)(0.25f, 0.75f)).x, blue, 1.0f));
}
