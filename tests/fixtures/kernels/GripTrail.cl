// The OpenCL C of GripTrail.slang.
// The color of a texture at a pixel of the output, and nothing beyond the texture's edge.
#define COLOR_AT(name) (inside(gripTexCoord(name, imagePixel)) ? gripSample(name, imagePixel) : (float4)(0.0f))

bool inside(float2 place)
{
    return place.x >= 0.0f && place.y >= 0.0f && place.x <= 1.0f && place.y <= 1.0f;
}

GRIP_KERNEL(fxGripKernel)
{
    const int2 texel = gripTexel();
    const float2 imagePixel = gripImagePixel(texel);
    float4 color = mix(COLOR_AT(source), COLOR_AT(previous), grip.values.mix);
    color.xyz = INVERT ? color.www - color.xyz : color.xyz * grip.values.boost;
    color = mix(color, gripSampleAt(ramp, (float2)(0.5f, 0.5f)), gripCircle(imagePixel, grip.values.center, grip.values.radius));
    const float4 over = COLOR_AT(stamp);
    gripWrite(destination, texel, over + color * (1.0f - over.w));
}
