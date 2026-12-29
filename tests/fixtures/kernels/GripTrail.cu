#include "slang-cuda-prelude.h"


#line 23 "GripTrail.slang"
struct TrailValues_0
{
    float mix_0;
    float2  center_0;
    float radius_0;
    float boost_0;
};


#line 30 "../../../kernels/GripKernel.slang"
struct GripTileMap_0
{
    float4  u_0;
    float4  v_0;
};


#line 43
struct GripTile_0
{
    float4  destinationBounds_0;
    float2  pixelScale_0;
    uint textureCount_0;
    uint reserved_0;
    FixedArray<GripTileMap_0, 16>  textures_0;
    float4  imageBounds_0;
};


#line 40 "GripTrail.slang"
struct GlobalParams_0
{
    TrailValues_0* values_0;
    GripTile_0* tile_0;
    CUtexObject source_0;
    CUtexObject previous_0;
    CUtexObject ramp_0;
    CUtexObject stamp_0;
    CUsurfObject destination_0;
    SamplerState bilinear_0;
    bool INVERT_0;
};


#line 40
extern "C" __constant__ GlobalParams_0 SLANG_globalParams;
#define globalParams_0 (&SLANG_globalParams)

#line 9341 "hlsl.meta.slang"
static __device__ float clamp_0(float x_0, float minBound_0, float maxBound_0)
{

#line 9353
    return (F32_min(((F32_max((x_0), (minBound_0)))), (maxBound_0)));
}


#line 14946
static __device__ float saturate_0(float x_1)
{

#line 14954
    return clamp_0(x_1, 0.0f, 1.0f);
}


#line 10374
static __device__ float dot_0(float2  x_2, float2  y_0)
{

#line 10401
    return x_2.x * y_0.x + x_2.y * y_0.y;
}


#line 12651
static __device__ float length_0(float2  x_3)
{

#line 12663
    return (F32_sqrt((dot_0(x_3, x_3))));
}


#line 13204
static __device__ float2  max_0(float2  x_4, float2  y_1)
{

#line 7575
    float2  result_0;

#line 7575
    int i_0 = int(0);

#line 7575
    for(;;)
    {

#line 7575
        if(i_0 < int(2))
        {
        }
        else
        {

#line 7575
            break;
        }

#line 7575
        *_slang_vector_get_element_ptr(&result_0, i_0) = (F32_max((_slang_vector_get_element(x_4, i_0)), (_slang_vector_get_element(y_1, i_0))));

#line 7575
        i_0 = i_0 + int(1);

#line 7575
    }

#line 7575
    return result_0;
}


#line 12709
static __device__ float4  lerp_0(float4  x_5, float4  y_2, float4  s_0)
{

#line 12721
    return x_5 + (y_2 - x_5) * s_0;
}


#line 7898
static __device__ bool all_0(bool2  x_6)
{

#line 7898
    bool result_1 = true;

#line 7898
    int i_1 = int(0);

#line 7950
    for(;;)
    {

#line 7950
        if(i_1 < int(2))
        {
        }
        else
        {

#line 7950
            break;
        }

#line 7951
        if(result_1)
        {

#line 7951
            result_1 = (bool((_slang_vector_get_element(x_6, i_1))));

#line 7951
        }
        else
        {

#line 7951
            result_1 = false;

#line 7951
        }

#line 7950
        i_1 = i_1 + int(1);

#line 7950
    }

    return result_1;
}


#line 60 "GripTrail.slang"
static __device__ GripTileMap_0 slang_ldg_0(GripTileMap_0 * ptr_0)
{

#line 60
    float4  _S1 = __ldg(&ptr_0->u_0);

#line 60
    float4  _S2 = __ldg(&ptr_0->v_0);

#line 60
    GripTileMap_0 _S3 = { _S1, _S2 };

#line 60
    return _S3;
}


#line 60
static __device__ float2  gripTexCoord_0(uint _S4, float2  _S5)
{

#line 92 "../../../kernels/GripKernel.slang"
    if(_S4 >= 16U)
    {
        return make_float2 (0.0f);
    }

#line 94
    GripTileMap_0 _S6 = slang_ldg_0(&globalParams_0->tile_0->textures_0[_S4]);

#line 94
    float4  _S7 = _S6.u_0;

#line 94
    float4  _S8 = _S6.v_0;


    return make_float2 (dot_0(float2 {_S7.x, _S7.y}, _S5) + _S6.u_0.z, dot_0(float2 {_S8.x, _S8.y}, _S5) + _S6.v_0.z);
}


#line 43 "GripTrail.slang"
static __device__ float4  colorAt_0(CUtexObject image_0, uint index_0, float2  imagePixel_0)
{

#line 43
    float2  _S9 = gripTexCoord_0(index_0, imagePixel_0);

#line 43
    bool _S10;


    if(all_0(_S9 >= make_float2 (0.0f)))
    {

#line 46
        _S10 = all_0(_S9 <= make_float2 (1.0f));

#line 46
    }
    else
    {

#line 46
        _S10 = false;

#line 46
    }

#line 46
    float4  _S11;

#line 46
    if(_S10)
    {

#line 46
        _S11 = (tex2DLod<float4 >((image_0), ((_S9)).x, ((_S9)).y, ((0.0f))));

#line 46
    }
    else
    {

#line 46
        _S11 = make_float4 (0.0f);

#line 46
    }

#line 46
    return _S11;
}


#line 112 "../../../kernels/GripKernel.slang"
static __device__ float gripEllipse_0(float2  imagePixel_1, float2  center_1, float2  radii_0)
{
    float2  r_0 = max_0(radii_0, make_float2 (0.00100000004749745f));
    float2  unit_0 = (imagePixel_1 - center_1) / r_0;
    float reach_0 = length_0(unit_0);
    float slope_0 = length_0(unit_0 / r_0);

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
        distance_0 = - (F32_min((r_0.x), (r_0.y)));

#line 118
    }
    return saturate_0(0.5f - distance_0) * saturate_0(2.0f * (F32_min((radii_0.x), (radii_0.y))));
}


static __device__ float gripCircle_0(float2  imagePixel_2, float2  center_2, float radius_1)
{
    return gripEllipse_0(imagePixel_2, center_2, make_float2 (radius_1));
}


#line 2840 "core.meta.slang"
static __device__ uint2  gripTileSize_0()
{

#line 2840
    float4  _S12 = __ldg(&globalParams_0->tile_0->destinationBounds_0);

#line 57 "../../../kernels/GripKernel.slang"
    return make_uint2 (uint(_S12.z - _S12.x), uint(_S12.w - _S12.y));
}


#line 57
static __device__ bool gripInsideTile_0(uint2  _S13)
{

#line 57
    uint2  _S14 = gripTileSize_0();

#line 57
    bool _S15;

#line 65
    if((_S13.x) < (_S14.x))
    {

#line 65
        _S15 = (_S13.y) < (_S14.y);

#line 65
    }
    else
    {

#line 65
        _S15 = false;

#line 65
    }

#line 65
    return _S15;
}


#line 65
static __device__ float2  gripImagePixel_0(uint2  _S16)
{

#line 65
    float4  _S17 = __ldg(&globalParams_0->tile_0->destinationBounds_0);

#line 65
    uint _S18 = __ldg(&globalParams_0->tile_0->reserved_0);

#line 73
    if((_S18 & 1U) != 0U)
    {
        return make_float2 (_S17.x + float(_S16.x) + 0.5f, _S17.y + float(_S16.y) + 0.5f);
    }
    return make_float2 (_S17.x + float(_S16.x) + 0.5f, _S17.w - float(_S16.y) - 0.5f);
}


#line 53 "GripTrail.slang"
extern "C" __global__ void fxGripKernel()
{

#line 53
    uint3  _S19 = blockIdx * blockDim + threadIdx;

    uint2  _S20 = uint2 {_S19.x, _S19.y};

#line 55
    bool _S21 = gripInsideTile_0(_S20);

#line 55
    if(!_S21)
    {
        return;
    }

#line 57
    float2  _S22 = gripImagePixel_0(_S20);


    float4  _S23 = colorAt_0(globalParams_0->source_0, 0U, _S22);

#line 60
    float4  _S24 = colorAt_0(globalParams_0->previous_0, 1U, _S22);

#line 60
    float _S25 = __ldg(&globalParams_0->values_0->mix_0);

#line 60
    float4  color_0 = lerp_0(_S23, _S24, make_float4 (_S25));

#line 60
    float3  _S26;
    if(globalParams_0->INVERT_0)
    {

#line 61
        float4  _S27 = color_0;

#line 61
        _S26 = make_float3 (color_0.w) - float3 {_S27.x, _S27.y, _S27.z};

#line 61
    }
    else
    {

#line 61
        float4  _S28 = color_0;

#line 61
        float3  _S29 = float3 {_S28.x, _S28.y, _S28.z};

#line 61
        float _S30 = __ldg(&globalParams_0->values_0->boost_0);

#line 61
        _S26 = _S29 * make_float3 (_S30);

#line 61
    }

#line 61
    float3  _S31 = _S26;

#line 61
    color_0.x = _S31.x;
    color_0.y = _S31.y;
    color_0.z = _S31.z;

#line 62
    float4  _S32 = color_0;

#line 62
    float2  _S33 = make_float2 (0.5f, 0.5f);

#line 62
    float4  _S34 = (tex2DLod<float4 >((globalParams_0->ramp_0), ((_S33)).x, ((_S33)).y, ((0.0f))));

#line 62
    float2  _S35 = __ldg(&globalParams_0->values_0->center_0);

#line 62
    float _S36 = __ldg(&globalParams_0->values_0->radius_0);

#line 62
    float4  _S37 = lerp_0(_S32, _S34, make_float4 (gripCircle_0(_S22, _S35, _S36)));

#line 62
    color_0 = _S37;
    float4  over_0 = colorAt_0(globalParams_0->stamp_0, 3U, _S22);
    surf2Dwrite<float4 >((over_0 + _S37 * make_float4 (1.0f - over_0.w)), (globalParams_0->destination_0), ((_S20)).x * 16, ((_S20)).y, SLANG_CUDA_BOUNDARY_MODE);
    return;
}

