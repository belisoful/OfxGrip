#include "slang-cuda-prelude.h"


#line 12 "GripShapes.slang"
struct ShapeValues_0
{
    float2  center_0;
    float2  radii_0;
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


#line 5423 "hlsl.meta.slang"
struct GlobalParams_0
{
    ShapeValues_0* values_0;
    GripTile_0* tile_0;
    CUsurfObject destination_0;
};


#line 5423
extern "C" __constant__ GlobalParams_0 SLANG_globalParams;
#define globalParams_0 (&SLANG_globalParams)

#line 9341
static __device__ float clamp_0(float x_0, float minBound_0, float maxBound_0)
{

#line 9353
    return (F32_min(((F32_max((x_0), (minBound_0)))), (maxBound_0)));
}


#line 10374
static __device__ float dot_0(float2  x_1, float2  y_0)
{

#line 10401
    return x_1.x * y_0.x + x_1.y * y_0.y;
}


#line 14946
static __device__ float saturate_0(float x_2)
{

#line 14954
    return clamp_0(x_2, 0.0f, 1.0f);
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


#line 13461
static __device__ float2  min_0(float2  x_5, float2  y_2)
{

#line 7575
    float2  result_1;

#line 7575
    int i_1 = int(0);

#line 7575
    for(;;)
    {

#line 7575
        if(i_1 < int(2))
        {
        }
        else
        {

#line 7575
            break;
        }

#line 7575
        *_slang_vector_get_element_ptr(&result_1, i_1) = (F32_min((_slang_vector_get_element(x_5, i_1)), (_slang_vector_get_element(y_2, i_1))));

#line 7575
        i_1 = i_1 + int(1);

#line 7575
    }

#line 7575
    return result_1;
}


#line 102 "../../../kernels/GripKernel.slang"
static __device__ float gripRect_0(float2  imagePixel_0, float2  corner_0, float2  oppositeCorner_0)
{


    float2  overlap_0 = max_0(min_0(imagePixel_0 + make_float2 (0.5f), max_0(corner_0, oppositeCorner_0)) - max_0(imagePixel_0 - make_float2 (0.5f), min_0(corner_0, oppositeCorner_0)), make_float2 (0.0f));
    return overlap_0.x * overlap_0.y;
}



static __device__ float gripEllipse_0(float2  imagePixel_1, float2  center_1, float2  radii_1)
{
    float2  r_0 = max_0(radii_1, make_float2 (0.00100000004749745f));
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
    return saturate_0(0.5f - distance_0) * saturate_0(2.0f * (F32_min((radii_1.x), (radii_1.y))));
}


static __device__ float gripCircle_0(float2  imagePixel_2, float2  center_2, float radius_0)
{
    return gripEllipse_0(imagePixel_2, center_2, make_float2 (radius_0));
}


#line 2840 "core.meta.slang"
static __device__ uint2  gripTileSize_0()
{

#line 2840
    float4  _S1 = __ldg(&globalParams_0->tile_0->destinationBounds_0);

#line 57 "../../../kernels/GripKernel.slang"
    return make_uint2 (uint(_S1.z - _S1.x), uint(_S1.w - _S1.y));
}


#line 57
static __device__ bool gripInsideTile_0(uint2  _S2)
{

#line 57
    uint2  _S3 = gripTileSize_0();

#line 57
    bool _S4;

#line 65
    if((_S2.x) < (_S3.x))
    {

#line 65
        _S4 = (_S2.y) < (_S3.y);

#line 65
    }
    else
    {

#line 65
        _S4 = false;

#line 65
    }

#line 65
    return _S4;
}


#line 65
static __device__ float2  gripImagePixel_0(uint2  _S5)
{

#line 65
    float4  _S6 = __ldg(&globalParams_0->tile_0->destinationBounds_0);

#line 65
    uint _S7 = __ldg(&globalParams_0->tile_0->reserved_0);

#line 73
    if((_S7 & 1U) != 0U)
    {
        return make_float2 (_S6.x + float(_S5.x) + 0.5f, _S6.y + float(_S5.y) + 0.5f);
    }
    return make_float2 (_S6.x + float(_S5.x) + 0.5f, _S6.w - float(_S5.y) - 0.5f);
}


#line 26 "GripShapes.slang"
extern "C" __global__ void fxGripKernel()
{

#line 26
    uint3  _S8 = blockIdx * blockDim + threadIdx;

    uint2  _S9 = uint2 {_S8.x, _S8.y};

#line 28
    bool _S10 = gripInsideTile_0(_S9);

#line 28
    if(!_S10)
    {
        return;
    }

#line 30
    float2  _S11 = gripImagePixel_0(_S9);

#line 30
    float2  _S12 = __ldg(&globalParams_0->values_0->center_0);

#line 30
    float2  _S13 = __ldg(&globalParams_0->values_0->radii_0);


    float _S14 = gripRect_0(_S11, _S12, _S13);

#line 33
    float2  _S15 = __ldg(&globalParams_0->values_0->center_0);

#line 33
    float2  _S16 = __ldg(&globalParams_0->values_0->radii_0);
    float _S17 = gripCircle_0(_S11, _S15, _S16.y);

#line 34
    float2  _S18 = __ldg(&globalParams_0->values_0->center_0);

#line 34
    float2  _S19 = __ldg(&globalParams_0->values_0->radii_0);

#line 33
    surf2Dwrite<float4 >((make_float4 (_S14, _S17, gripEllipse_0(_S11, _S18, _S19), 1.0f)), (globalParams_0->destination_0), ((_S9)).x * 16, ((_S9)).y, SLANG_CUDA_BOUNDARY_MODE);


    return;
}

