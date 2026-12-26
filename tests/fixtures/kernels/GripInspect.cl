// The OpenCL C of GripInspect.slang.
GRIP_KERNEL(fxGripKernel)
{
    const int2 texel = gripTexel();
    const float2 imagePixel = gripImagePixel(texel);
    float4 result;
    switch (MODE) {
    case 1: result = (float4)(imagePixel, grip.pixelScale); break;
    case 2: result = (float4)(gripTexCoord(first, imagePixel), gripTexCoord(second, imagePixel)); break;
    case 3: result = gripSample(first, imagePixel) - gripSample(second, imagePixel); break;
    case 4: result = (float4)(grip.values.center, (float)grip.values.invert, (float)grip.values.count); break;
    case 5: result = (float4)(grip.values.level, (float)grip.values.small, (float)grip.values.byte, grip.values.unbound); break;
    case 6: result = (float4)(gripSample(mask, imagePixel).xy, gripLoad(ramp, (int2)(2, 0)).z, (float)(destination_index + 1)); break;
    case 7: {
        const float4 color = gripSample(first, imagePixel);
        result = (float4)(color.x, 0.0f, 0.0f, color.w);
        break;
    }
    case 8: result = (float4)(FILL); break;
    case 9: result = (float4)(gripImageCoord(imagePixel), grip.imageBounds.zw - grip.imageBounds.xy); break;
    default: result = (float4)(grip.values.radius, grip.values.gain, (float)TAPS, 1.0f); break;
    }
    gripWrite(destination, texel, result);
}
