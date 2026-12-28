// GripColorConvert.cl
// Copyright © 2026 Belisoful. MIT License.
//
// The OpenCL C of GripColorConvert.slang. Both follow core/ColorGamut.cpp.

float gripPow(float base, float exponent)
{
    return base > 0.0f ? exp(exponent * log(base)) : 0.0f;
}

typedef struct {
    float threshold;
    float slope;
    float offset;
    float scale;
    float exponent;
} GripCurve;

GripCurve gripCurve(float threshold, float slope, float offset, float scale, float exponent)
{
    GripCurve curve;
    curve.threshold = threshold;
    curve.slope = slope;
    curve.offset = offset;
    curve.scale = scale;
    curve.exponent = exponent;
    return curve;
}

GripCurve gripDecodeCurve(int transfer)
{
    switch (transfer) {
    case 1: return gripCurve(0.04045f, 1.0f / 12.92f, 0.055f, 1.0f / 1.055f, 2.4f);
    case 2: return gripCurve(0.081f, 1.0f / 4.5f, 0.099f, 1.0f / 1.099f, 1.0f / 0.45f);
    case 3: return gripCurve(-1.0f, 1.0f, 0.0f, 1.0f, 1.8f);
    case 4: return gripCurve(-1.0f, 1.0f, 0.0f, 1.0f, 2.2f);
    case 5: return gripCurve(-1.0f, 1.0f, 0.0f, 1.0f, 2.4f);
    case 6: return gripCurve(-1.0f, 1.0f, 0.0f, 1.0f, 2.6f);
    default: return gripCurve(-1.0f, 1.0f, 0.0f, 1.0f, 1.0f);
    }
}

GripCurve gripEncodeCurve(int transfer)
{
    switch (transfer) {
    case 1: return gripCurve(0.0031308f, 12.92f, 0.055f, 1.055f, 1.0f / 2.4f);
    case 2: return gripCurve(0.018f, 4.5f, 0.099f, 1.099f, 0.45f);
    case 3: return gripCurve(-1.0f, 1.0f, 0.0f, 1.0f, 1.0f / 1.8f);
    case 4: return gripCurve(-1.0f, 1.0f, 0.0f, 1.0f, 1.0f / 2.2f);
    case 5: return gripCurve(-1.0f, 1.0f, 0.0f, 1.0f, 1.0f / 2.4f);
    case 6: return gripCurve(-1.0f, 1.0f, 0.0f, 1.0f, 1.0f / 2.6f);
    default: return gripCurve(-1.0f, 1.0f, 0.0f, 1.0f, 1.0f);
    }
}

float gripDecode(int transfer, float encoded)
{
    if (transfer == 0) {
        return encoded;
    }
    if (transfer == 7) {
        const float p = gripPow(clamp(encoded, 0.0f, 1.0f), 1.0f / 78.84375f);
        return gripPow(max(p - 0.8359375f, 0.0f) / (18.8515625f - 18.6875f * p), 1.0f / 0.1593017578125f);
    }
    if (transfer == 8) {
        const float e = clamp(encoded, 0.0f, 1.0f);
        return e <= 0.5f ? e * e / 3.0f : (exp((e - 0.55991073f) / 0.17883277f) + 0.28466892f) / 12.0f;
    }
    const GripCurve curve = gripDecodeCurve(transfer);
    const float magnitude = fabs(encoded);
    const float light = magnitude <= curve.threshold ? magnitude * curve.slope : gripPow((magnitude + curve.offset) * curve.scale, curve.exponent);
    return encoded < 0.0f ? -light : light;
}

float gripEncode(int transfer, float light)
{
    if (transfer == 0) {
        return light;
    }
    if (transfer == 7) {
        const float p = gripPow(clamp(light, 0.0f, 1.0f), 0.1593017578125f);
        return gripPow((0.8359375f + 18.8515625f * p) / (1.0f + 18.6875f * p), 78.84375f);
    }
    if (transfer == 8) {
        const float l = clamp(light, 0.0f, 1.0f);
        return l <= 1.0f / 12.0f ? sqrt(3.0f * l) : 0.17883277f * log(12.0f * l - 0.28466892f) + 0.55991073f;
    }
    const GripCurve curve = gripEncodeCurve(transfer);
    const float magnitude = fabs(light);
    const float encoded = magnitude <= curve.threshold ? magnitude * curve.slope : curve.scale * gripPow(magnitude, curve.exponent) - curve.offset;
    return light < 0.0f ? -encoded : encoded;
}

GRIP_KERNEL(gripColorConvert)
{
    const int2 texel = gripTexel();
    const float4 color = gripSample(source, gripImagePixel(texel));
    const int decode = grip.values.decode;
    const int encode = grip.values.encode;
    const bool unpremultiply = (decode != 0 || encode != 0) && grip.values.premultiplied != 0 && color.w > 0.0f;
    float3 rgb = unpremultiply ? color.xyz / color.w : color.xyz;
    rgb = (float3)(gripDecode(decode, rgb.x), gripDecode(decode, rgb.y), gripDecode(decode, rgb.z));
    // The identity would mix an infinite channel into the others.
    bool gamut = any(grip.values.row0 != (float3)(1.0f, 0.0f, 0.0f)) || any(grip.values.row1 != (float3)(0.0f, 1.0f, 0.0f)) || any(grip.values.row2 != (float3)(0.0f, 0.0f, 1.0f));
    if (gamut) {
        rgb = (float3)(dot(grip.values.row0, rgb), dot(grip.values.row1, rgb), dot(grip.values.row2, rgb));
    }
    rgb = (float3)(gripEncode(encode, rgb.x), gripEncode(encode, rgb.y), gripEncode(encode, rgb.z));
    gripWrite(destination, texel, (float4)(unpremultiply ? rgb * color.w : rgb, color.w));
}
