#include "slang-cuda-prelude.h"


#line 24 "GripResample.slang"
struct GripResampleUniforms_0
{
    float4  row0_0;
    float4  row1_0;
    float4  row2_0;
    float4  bounds_0;
    int filterMode_0;
    int grid_0;
    int imageAlpha_0;
};


#line 30 "GripKernel.slang"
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


#line 48 "GripResample.slang"
struct GlobalParams_0
{
    GripResampleUniforms_0* uniforms_0;
    GripTile_0* tile_0;
    CUtexObject image_0;
    CUsurfObject destination_0;
    SamplerState bilinear_0;
};


#line 48
extern "C" __constant__ GlobalParams_0 SLANG_globalParams;
#define globalParams_0 (&SLANG_globalParams)

#line 12709 "hlsl.meta.slang"
static __device__ float4  lerp_0(float4  x_0, float4  y_0, float4  s_0)
{

#line 12721
    return x_0 + (y_0 - x_0) * s_0;
}


#line 10374
static __device__ float dot_0(float2  x_1, float2  y_1)
{

#line 10401
    return x_1.x * y_1.x + x_1.y * y_1.y;
}


#line 11426
static __device__ float2  floor_0(float2  x_2)
{

#line 7569
    float2  result_0;

#line 7569
    int i_0 = int(0);

#line 7569
    for(;;)
    {

#line 7569
        if(i_0 < int(2))
        {
        }
        else
        {

#line 7569
            break;
        }

#line 7569
        *_slang_vector_get_element_ptr(&result_0, i_0) = (F32_floor((_slang_vector_get_element(x_2, i_0))));

#line 7569
        i_0 = i_0 + int(1);

#line 7569
    }

#line 7569
    return result_0;
}


#line 10374
static __device__ float dot_1(float3  x_3, float3  y_2)
{

#line 10401
    return x_3.x * y_2.x + x_3.y * y_2.y + x_3.z * y_2.z;
}


#line 96 "GripResample.slang"
static __device__ GripTileMap_0 slang_ldg_0(GripTileMap_0 * ptr_0)
{

#line 96
    float4  _S1 = __ldg(&ptr_0->u_0);

#line 96
    float4  _S2 = __ldg(&ptr_0->v_0);

#line 96
    GripTileMap_0 _S3 = { _S1, _S2 };

#line 96
    return _S3;
}


#line 105
static __device__ float2  gripTexCoord_0(uint _S4, float2  _S5)
{

#line 92 "GripKernel.slang"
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


#line 42 "GripResample.slang"
static __device__ float4  gripResampleTexel_0(float2  cell_0)
{
    float _S9 = cell_0.x;

#line 44
    float4  _S10 = __ldg(&globalParams_0->uniforms_0->bounds_0);

#line 44
    bool _S11;

#line 44
    if(_S9 < (_S10.x))
    {

#line 44
        _S11 = true;

#line 44
    }
    else
    {

#line 44
        float _S12 = cell_0.y;

#line 44
        float4  _S13 = __ldg(&globalParams_0->uniforms_0->bounds_0);

#line 44
        _S11 = _S12 < (_S13.y);

#line 44
    }

#line 44
    if(_S11)
    {

#line 44
        _S11 = true;

#line 44
    }
    else
    {

#line 44
        float4  _S14 = __ldg(&globalParams_0->uniforms_0->bounds_0);

#line 44
        _S11 = _S9 >= (_S14.z);

#line 44
    }

#line 44
    if(_S11)
    {

#line 44
        _S11 = true;

#line 44
    }
    else
    {

#line 44
        float _S15 = cell_0.y;

#line 44
        float4  _S16 = __ldg(&globalParams_0->uniforms_0->bounds_0);

#line 44
        _S11 = _S15 >= (_S16.w);

#line 44
    }

#line 44
    if(_S11)
    {
        return make_float4 (0.0f);
    }

#line 46
    float2  _S17 = gripTexCoord_0(0U, cell_0 + make_float2 (0.5f));

    return (tex2DLod<float4 >((globalParams_0->image_0), ((_S17)).x, ((_S17)).y, ((0.0f))));
}


static __device__ float4  gripCubicWeights_0(float t_0)
{
    float t2_0 = t_0 * t_0;
    float t3_0 = t2_0 * t_0;
    float _S18 = 0.5f * t_0;

#line 56
    return make_float4 (-0.5f * t3_0 + t2_0 - _S18, 1.5f * t3_0 - 2.5f * t2_0 + 1.0f, -1.5f * t3_0 + 2.0f * t2_0 + _S18, 0.5f * t3_0 - 0.5f * t2_0);
}

static __device__ float4  gripResampleAt_0(float2  position_0)
{

#line 59
    int _S19 = __ldg(&globalParams_0->uniforms_0->filterMode_0);

    if(_S19 == int(0))
    {
        return gripResampleTexel_0(floor_0(position_0));
    }
    float2  _S20 = position_0 - make_float2 (0.5f);

#line 65
    float2  base_0 = floor_0(_S20);
    float2  t_1 = _S20 - base_0;

#line 66
    int _S21 = __ldg(&globalParams_0->uniforms_0->filterMode_0);
    if(_S21 == int(1))
    {
        float4  _S22 = make_float4 (t_1.x);

        return lerp_0(lerp_0(gripResampleTexel_0(base_0), gripResampleTexel_0(base_0 + make_float2 (1.0f, 0.0f)), _S22), lerp_0(gripResampleTexel_0(base_0 + make_float2 (0.0f, 1.0f)), gripResampleTexel_0(base_0 + make_float2 (1.0f, 1.0f)), _S22), make_float4 (t_1.y));
    }
    float4  _S23 = gripCubicWeights_0(t_1.x);
    float4  _S24 = gripCubicWeights_0(t_1.y);
    float4  _S25 = make_float4 (0.0f);

#line 75
    int j_0 = int(0);

#line 75
    float4  sum_0 = _S25;
    for(;;)
    {

#line 76
        if(j_0 < int(4))
        {
        }
        else
        {

#line 76
            break;
        }

#line 76
        int i_1 = int(0);

        for(;;)
        {

#line 78
            if(i_1 < int(4))
            {
            }
            else
            {

#line 78
                break;
            }
            float4  sum_1 = sum_0 + gripResampleTexel_0(base_0 + make_float2 (float(i_1) - 1.0f, float(j_0) - 1.0f)) * make_float4 (_slang_vector_get_element(_S23, i_1) * _slang_vector_get_element(_S24, j_0));

#line 78
            i_1 = i_1 + int(1);

#line 78
            sum_0 = sum_1;

#line 78
        }

#line 76
        j_0 = j_0 + int(1);

#line 76
    }

#line 83
    return sum_0;
}


#line 2840 "core.meta.slang"
static __device__ uint2  gripTileSize_0()
{

#line 2840
    float4  _S26 = __ldg(&globalParams_0->tile_0->destinationBounds_0);

#line 57 "GripKernel.slang"
    return make_uint2 (uint(_S26.z - _S26.x), uint(_S26.w - _S26.y));
}


#line 57
static __device__ bool gripInsideTile_0(uint2  _S27)
{

#line 57
    uint2  _S28 = gripTileSize_0();

#line 57
    bool _S29;

#line 65
    if((_S27.x) < (_S28.x))
    {

#line 65
        _S29 = (_S27.y) < (_S28.y);

#line 65
    }
    else
    {

#line 65
        _S29 = false;

#line 65
    }

#line 65
    return _S29;
}


#line 65
static __device__ float2  gripImagePixel_0(uint2  _S30)
{

#line 65
    float4  _S31 = __ldg(&globalParams_0->tile_0->destinationBounds_0);

#line 65
    uint _S32 = __ldg(&globalParams_0->tile_0->reserved_0);

#line 73
    if((_S32 & 1U) != 0U)
    {
        return make_float2 (_S31.x + float(_S30.x) + 0.5f, _S31.y + float(_S30.y) + 0.5f);
    }
    return make_float2 (_S31.x + float(_S30.x) + 0.5f, _S31.w - float(_S30.y) - 0.5f);
}


#line 88 "GripResample.slang"
extern "C" __global__ void gripResample()
{

#line 88
    uint3  _S33 = blockIdx * blockDim + threadIdx;

    uint2  _S34 = uint2 {_S33.x, _S33.y};

#line 90
    bool _S35 = gripInsideTile_0(_S34);

#line 90
    if(!_S35)
    {
        return;
    }

#line 92
    float2  _S36 = gripImagePixel_0(_S34);

#line 92
    int _S37 = __ldg(&globalParams_0->uniforms_0->grid_0);


    float step_0 = 1.0f / float(_S37);
    float4  _S38 = make_float4 (0.0f);

#line 96
    int j_1 = int(0);

#line 96
    float4  sum_2 = _S38;
    for(;;)
    {

#line 97
        int _S39 = __ldg(&globalParams_0->uniforms_0->grid_0);

#line 97
        if(j_1 < _S39)
        {
        }
        else
        {

#line 97
            break;
        }

#line 97
        int i_2 = int(0);

#line 97
        float4  sum_3 = sum_2;

        for(;;)
        {

#line 99
            int _S40 = __ldg(&globalParams_0->uniforms_0->grid_0);

#line 99
            if(i_2 < _S40)
            {
            }
            else
            {

#line 99
                break;
            }
            float3  p_0 = make_float3 ((_S36 + (make_float2 (float(i_2), float(j_1)) + make_float2 (0.5f)) * make_float2 (step_0) - make_float2 (0.5f)).x, (_S36 + (make_float2 (float(i_2), float(j_1)) + make_float2 (0.5f)) * make_float2 (step_0) - make_float2 (0.5f)).y, 1.0f);

#line 101
            float4  _S41 = __ldg(&globalParams_0->uniforms_0->row2_0);
            float w_0 = dot_1(float3 {_S41.x, _S41.y, _S41.z}, p_0);
            if(w_0 > 0.0f)
            {

#line 103
                float4  _S42 = __ldg(&globalParams_0->uniforms_0->row0_0);

                float _S43 = dot_1(float3 {_S42.x, _S42.y, _S42.z}, p_0);

#line 105
                float4  _S44 = __ldg(&globalParams_0->uniforms_0->row1_0);

#line 105
                sum_3 = sum_3 + gripResampleAt_0(make_float2 (_S43, dot_1(float3 {_S44.x, _S44.y, _S44.z}, p_0)) / make_float2 (w_0));

#line 103
            }

#line 99
            i_2 = i_2 + int(1);

#line 99
        }

#line 97
        j_1 = j_1 + int(1);

#line 97
        sum_2 = sum_3;

#line 97
    }

#line 109
    float4  sum_4 = sum_2 * make_float4 (step_0 * step_0);

#line 109
    int _S45 = __ldg(&globalParams_0->uniforms_0->imageAlpha_0);
    if(_S45 != int(0))
    {

#line 110
        sum_2 = make_float4 (sum_4.x);

#line 110
    }
    else
    {

#line 110
        sum_2 = sum_4;

#line 110
    }

#line 110
    surf2Dwrite<float4 >((sum_2), (globalParams_0->destination_0), ((_S34)).x * 16, ((_S34)).y, SLANG_CUDA_BOUNDARY_MODE);
    return;
}

