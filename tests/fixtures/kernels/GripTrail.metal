#include <metal_stdlib>
#include <metal_math>
#include <metal_texture>
using namespace metal;

#line 30 "../../../kernels/GripKernel.slang"
struct GripTileMap_0
{
    float4 u_0;
    float4 v_0;
};


#line 43
struct GripTile_0
{
    float4 destinationBounds_0;
    float2 pixelScale_0;
    uint textureCount_0;
    uint reserved_0;
    array<GripTileMap_0, int(16)> textures_0;
    float4 imageBounds_0;
};


#line 23 "GripTrail.slang"
struct TrailValues_0
{
    float mix_0;
    float2 center_0;
    float radius_0;
    float boost_0;
};


#line 5423 "hlsl.meta.slang"
struct KernelContext_0
{
    GripTile_0 constant* tile_0;
    sampler bilinear_0;
    texture2d<float, access::sample> source_0;
    texture2d<float, access::sample> previous_0;
    TrailValues_0 constant* values_0;
    texture2d<float, access::sample> ramp_0;
    texture2d<float, access::sample> stamp_0;
    texture2d<float, access::read_write> destination_0;
};


#line 5423
float2 gripTexCoord_0(uint _S1, float2 _S2, KernelContext_0 thread* kernelContext_0)
{

#line 92 "../../../kernels/GripKernel.slang"
    if(_S1 >= 16U)
    {
        return float2(0.0f) ;
    }

    return float2(dot(kernelContext_0->tile_0->textures_0[_S1].u_0.xy, _S2) + kernelContext_0->tile_0->textures_0[_S1].u_0.z, dot(kernelContext_0->tile_0->textures_0[_S1].v_0.xy, _S2) + kernelContext_0->tile_0->textures_0[_S1].v_0.z);
}


#line 43 "GripTrail.slang"
float4 colorAt_0(texture2d<float, access::sample> image_0, uint index_0, float2 imagePixel_0, KernelContext_0 thread* kernelContext_1)
{

#line 43
    float2 _S3 = gripTexCoord_0(index_0, imagePixel_0, kernelContext_1);

#line 43
    bool _S4;


    if(all(_S3 >= (float2(0.0f) )))
    {

#line 46
        _S4 = all(_S3 <= (float2(1.0f) ));

#line 46
    }
    else
    {

#line 46
        _S4 = false;

#line 46
    }

#line 46
    float4 _S5;

#line 46
    if(_S4)
    {

#line 46
        _S5 = ((image_0).sample((kernelContext_1->bilinear_0), (_S3), level((0.0f))));

#line 46
    }
    else
    {

#line 46
        _S5 = float4(0.0f) ;

#line 46
    }

#line 46
    return _S5;
}


#line 40
constant bool fc_INVERT_0 [[function_constant(0)]];
constant bool INVERT_0 = is_function_constant_defined(fc_INVERT_0) ? fc_INVERT_0 : false;

#line 112 "../../../kernels/GripKernel.slang"
float gripEllipse_0(float2 imagePixel_1, float2 center_1, float2 radii_0)
{
    float2 r_0 = max(radii_0, float2(0.00100000004749745f) );
    float2 unit_0 = (imagePixel_1 - center_1) / r_0;
    float reach_0 = length(unit_0);
    float slope_0 = length(unit_0 / r_0);

#line 117
    float distance_0;
    if(slope_0 > 0.0f)
    {

#line 118
        distance_0 = reach_0 * (reach_0 - 1.0f) / slope_0;

#line 118
    }
    else
    {

#line 118
        distance_0 = - min(r_0.x, r_0.y);

#line 118
    }
    return saturate(0.5f - distance_0) * saturate(2.0f * min(radii_0.x, radii_0.y));
}


float gripCircle_0(float2 imagePixel_2, float2 center_2, float radius_1)
{
    return gripEllipse_0(imagePixel_2, center_2, float2(radius_1) );
}


#line 2839 "core.meta.slang"
uint2 gripTileSize_0(KernelContext_0 thread* kernelContext_2)
{

#line 57 "../../../kernels/GripKernel.slang"
    return uint2(uint(kernelContext_2->tile_0->destinationBounds_0.z - kernelContext_2->tile_0->destinationBounds_0.x), uint(kernelContext_2->tile_0->destinationBounds_0.w - kernelContext_2->tile_0->destinationBounds_0.y));
}


#line 57
bool gripInsideTile_0(uint2 _S6, KernelContext_0 thread* kernelContext_3)
{

#line 57
    uint2 _S7 = gripTileSize_0(kernelContext_3);

#line 57
    bool _S8;

#line 65
    if((_S6.x) < (_S7.x))
    {

#line 65
        _S8 = (_S6.y) < (_S7.y);

#line 65
    }
    else
    {

#line 65
        _S8 = false;

#line 65
    }

#line 65
    return _S8;
}


#line 65
float2 gripImagePixel_0(uint2 _S9, KernelContext_0 thread* kernelContext_4)
{

#line 65
    float4 d_0 = kernelContext_4->tile_0->destinationBounds_0;

#line 73
    if(((kernelContext_4->tile_0->reserved_0) & 1U) != 0U)
    {
        return float2(d_0.x + float(_S9.x) + 0.5f, d_0.y + float(_S9.y) + 0.5f);
    }
    return float2(d_0.x + float(_S9.x) + 0.5f, d_0.w - float(_S9.y) - 0.5f);
}


#line 53 "GripTrail.slang"
[[kernel]] void fxGripKernel(uint3 tid_0 [[thread_position_in_grid]], GripTile_0 constant* tile_1 [[buffer(1)]], sampler bilinear_1 [[sampler(0)]], texture2d<float, access::sample> source_1 [[texture(0)]], texture2d<float, access::sample> previous_1 [[texture(1)]], TrailValues_0 constant* values_1 [[buffer(0)]], texture2d<float, access::sample> ramp_1 [[texture(2)]], texture2d<float, access::sample> stamp_1 [[texture(3)]], texture2d<float, access::read_write> destination_1 [[texture(4)]])
{

#line 53
    thread KernelContext_0 kernelContext_5;

#line 53
    (&kernelContext_5)->tile_0 = tile_1;

#line 53
    (&kernelContext_5)->bilinear_0 = bilinear_1;

#line 53
    (&kernelContext_5)->source_0 = source_1;

#line 53
    (&kernelContext_5)->previous_0 = previous_1;

#line 53
    (&kernelContext_5)->values_0 = values_1;

#line 53
    (&kernelContext_5)->ramp_0 = ramp_1;

#line 53
    (&kernelContext_5)->stamp_0 = stamp_1;

#line 53
    (&kernelContext_5)->destination_0 = destination_1;

    uint2 _S10 = tid_0.xy;

#line 55
    bool _S11 = gripInsideTile_0(_S10, &kernelContext_5);

#line 55
    if(!_S11)
    {
        return;
    }

#line 57
    float2 _S12 = gripImagePixel_0(_S10, &kernelContext_5);

#line 57
    float4 _S13 = colorAt_0((&kernelContext_5)->source_0, 0U, _S12, &kernelContext_5);

#line 57
    float4 _S14 = colorAt_0((&kernelContext_5)->previous_0, 1U, _S12, &kernelContext_5);


    thread float4 color_0 = mix(_S13, _S14, float4((&kernelContext_5)->values_0->mix_0) );

#line 60
    float3 _S15;
    if(INVERT_0)
    {

#line 61
        _S15 = float3(color_0.w)  - color_0.xyz;

#line 61
    }
    else
    {

#line 61
        _S15 = color_0.xyz * float3((&kernelContext_5)->values_0->boost_0) ;

#line 61
    }

#line 61
    color_0.xyz = _S15;
    float4 _S16 = mix(color_0, (((&kernelContext_5)->ramp_0).sample(((&kernelContext_5)->bilinear_0), (float2(0.5f, 0.5f)), level((0.0f)))), float4(gripCircle_0(_S12, (&kernelContext_5)->values_0->center_0, (&kernelContext_5)->values_0->radius_0)) );

#line 62
    color_0 = _S16;

#line 62
    float4 _S17 = colorAt_0((&kernelContext_5)->stamp_0, 3U, _S12, &kernelContext_5);

    (&kernelContext_5)->destination_0.write(_S17 + _S16 * float4((1.0f - _S17.w)) ,_S10);
    return;
}

