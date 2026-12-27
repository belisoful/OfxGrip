#include "slang-cuda-prelude.h"


#line 14 "Soften.slang"
struct SoftenValues_0
{
    float radius_0;
    float edge_0;
    float curve_0;
    bool hasMatte_0;
};


#line 30 "../../kernels/GripKernel.slang"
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
    SoftenValues_0* values_0;
    GripTile_0* tile_0;
    CUtexObject source_0;
    CUtexObject matte_0;
    CUsurfObject destination_0;
};


#line 5423
extern "C" __constant__ GlobalParams_0 SLANG_globalParams;
#define globalParams_0 (&SLANG_globalParams)

#line 12709
static __device__ float4  lerp_0(float4  x_0, float4  y_0, float4  s_0)
{

#line 12721
    return x_0 + (y_0 - x_0) * s_0;
}


#line 8082
static __device__ bool any_0(bool2  x_1)
{

#line 8082
    bool result_0 = false;

#line 8082
    int i_0 = int(0);

#line 8142
    for(;;)
    {

#line 8142
        if(i_0 < int(2))
        {
        }
        else
        {

#line 8142
            break;
        }

#line 8143
        if(result_0)
        {

#line 8143
            result_0 = true;

#line 8143
        }
        else
        {

#line 8143
            result_0 = (bool((_slang_vector_get_element(x_1, i_0))));

#line 8143
        }

#line 8142
        i_0 = i_0 + int(1);

#line 8142
    }

    return result_0;
}


#line 12691
static __device__ float lerp_1(float x_2, float y_1, float s_1)
{

#line 12703
    return x_2 + (y_1 - x_2) * s_1;
}


#line 7674
static __device__ float2  abs_0(float2  x_3)
{

#line 7569
    float2  result_1;

#line 7569
    int i_1 = int(0);

#line 7569
    for(;;)
    {

#line 7569
        if(i_1 < int(2))
        {
        }
        else
        {

#line 7569
            break;
        }

#line 7569
        *_slang_vector_get_element_ptr(&result_1, i_1) = (F32_abs((_slang_vector_get_element(x_3, i_1))));

#line 7569
        i_1 = i_1 + int(1);

#line 7569
    }

#line 7569
    return result_1;
}


#line 15069
static __device__ int2  sign_0(float2  x_4)
{

#line 7569
    int2  result_2;

#line 7569
    int i_2 = int(0);

#line 7569
    for(;;)
    {

#line 7569
        if(i_2 < int(2))
        {
        }
        else
        {

#line 7569
            break;
        }

#line 7569
        *_slang_vector_get_element_ptr(&result_2, i_2) = (F32_sign((_slang_vector_get_element(x_4, i_2))));

#line 7569
        i_2 = i_2 + int(1);

#line 7569
    }

#line 7569
    return result_2;
}


#line 11426
static __device__ float2  floor_0(float2  x_5)
{

#line 7569
    float2  result_3;

#line 7569
    int i_3 = int(0);

#line 7569
    for(;;)
    {

#line 7569
        if(i_3 < int(2))
        {
        }
        else
        {

#line 7569
            break;
        }

#line 7569
        *_slang_vector_get_element_ptr(&result_3, i_3) = (F32_floor((_slang_vector_get_element(x_5, i_3))));

#line 7569
        i_3 = i_3 + int(1);

#line 7569
    }

#line 7569
    return result_3;
}


#line 10374
static __device__ float dot_0(float2  x_6, float2  y_2)
{

#line 10401
    return x_6.x * y_2.x + x_6.y * y_2.y;
}


#line 4235
static __device__ GripTileMap_0 slang_ldg_0(GripTileMap_0 * ptr_0)
{

#line 4235
    float4  _S1 = __ldg(&ptr_0->u_0);

#line 4235
    float4  _S2 = __ldg(&ptr_0->v_0);

#line 4235
    GripTileMap_0 _S3 = { _S1, _S2 };

#line 4235
    return _S3;
}


#line 484 "core"
static __device__ float2  gripTexCoord_0(uint _S4, float2  _S5)
{

#line 92 "../../kernels/GripKernel.slang"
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


#line 32 "Soften.slang"
static __device__ int2  texelAt_0(CUtexObject image_0, uint index_0, float2  imagePixel_0)
{
    uint width_0;

#line 34
    uint height_0;
    {uint32_t w, h; asm("txq.width.b32 %0, [%2]; txq.height.b32 %1, [%2];" : "=r"(w), "=r"(h) : "l"((image_0))); *((&width_0)) = w;*((&height_0)) = h;};

#line 35
    float2  _S9 = gripTexCoord_0(index_0, imagePixel_0);
    float2  _S10 = floor_0(_S9 * make_float2 (float(width_0), float(height_0)));

#line 36
    int2  _S11 = make_int2 ((int)_S10.x, (int)_S10.y);

#line 36
    return _S11;
}


static __device__ float4  texel_0(CUtexObject image_1, int2  at_0)
{
    uint width_1;

#line 42
    uint height_1;
    {uint32_t w, h; asm("txq.width.b32 %0, [%2]; txq.height.b32 %1, [%2];" : "=r"(w), "=r"(h) : "l"((image_1))); *((&width_1)) = w;*((&height_1)) = h;};

#line 43
    bool _S12;
    if(any_0(at_0 < make_int2 (int(0))))
    {

#line 44
        _S12 = true;

#line 44
    }
    else
    {

#line 44
        _S12 = (at_0.x) >= int(width_1);

#line 44
    }

#line 44
    if(_S12)
    {

#line 44
        _S12 = true;

#line 44
    }
    else
    {

#line 44
        _S12 = (at_0.y) >= int(height_1);

#line 44
    }

#line 44
    if(_S12)
    {
        return make_float4 (0.0f);
    }
    int3  _S13 = make_int3 (at_0.x, at_0.y, int(0));

#line 48
    float4  color_0 = (tex2Dfetch_int<float4 >((image_1), ((_S13)).x, ((_S13)).y, ((_S13)).z));
    float _S14 = color_0.w;

#line 49
    return make_float4 ((float3 {color_0.x, color_0.y, color_0.z} * make_float3 (_S14)).x, (float3 {color_0.x, color_0.y, color_0.z} * make_float3 (_S14)).y, (float3 {color_0.x, color_0.y, color_0.z} * make_float3 (_S14)).z, _S14);
}


#line 2840 "core.meta.slang"
static __device__ uint2  gripTileSize_0()
{

#line 2840
    float4  _S15 = __ldg(&globalParams_0->tile_0->destinationBounds_0);

#line 57 "../../kernels/GripKernel.slang"
    return make_uint2 (uint(_S15.z - _S15.x), uint(_S15.w - _S15.y));
}


#line 57
static __device__ bool gripInsideTile_0(uint2  _S16)
{

#line 57
    uint2  _S17 = gripTileSize_0();

#line 57
    bool _S18;

#line 65
    if((_S16.x) < (_S17.x))
    {

#line 65
        _S18 = (_S16.y) < (_S17.y);

#line 65
    }
    else
    {

#line 65
        _S18 = false;

#line 65
    }

#line 65
    return _S18;
}


#line 65
static __device__ float2  gripImagePixel_0(uint2  _S19)
{

#line 65
    float4  _S20 = __ldg(&globalParams_0->tile_0->destinationBounds_0);

#line 65
    uint _S21 = __ldg(&globalParams_0->tile_0->reserved_0);

#line 73
    if((_S21 & 1U) != 0U)
    {
        return make_float2 (_S20.x + float(_S19.x) + 0.5f, _S20.y + float(_S19.y) + 0.5f);
    }
    return make_float2 (_S20.x + float(_S19.x) + 0.5f, _S20.w - float(_S19.y) - 0.5f);
}


#line 56 "Soften.slang"
extern "C" __global__ void fxGripKernel()
{

#line 56
    float4  sum_0;

#line 56
    uint3  _S22 = blockIdx * blockDim + threadIdx;

    uint2  _S23 = uint2 {_S22.x, _S22.y};

#line 58
    bool _S24 = gripInsideTile_0(_S23);

#line 58
    if(!_S24)
    {
        return;
    }

#line 60
    float2  _S25 = gripImagePixel_0(_S23);


    int2  center_0 = texelAt_0(globalParams_0->source_0, 0U, _S25);
    float4  _S26 = make_float4 (0.0f);

#line 64
    float2  _S27 = __ldg(&globalParams_0->tile_0->pixelScale_0);


    float _S28 = _S27.y;

#line 67
    float2  _S29 = __ldg(&globalParams_0->tile_0->pixelScale_0);

#line 67
    float2  _S30 = make_float2 (1.0f, _S28 / _S29.x);

#line 67
    float _S31 = __ldg(&globalParams_0->values_0->radius_0);

#line 67
    float2  _S32 = _S30 * make_float2 (_S31 / 4.0f);

#line 67
    int y_3 = int(-4);

#line 67
    float4  sum_1 = _S26;

#line 67
    float total_0 = 0.0f;
    for(;;)
    {

#line 68
        if(y_3 <= int(4))
        {
        }
        else
        {

#line 68
            break;
        }

#line 68
        int x_7 = int(-4);

#line 68
        sum_0 = sum_1;

#line 68
        float total_1 = total_0;

        for(;;)
        {

#line 70
            if(x_7 <= int(4))
            {
            }
            else
            {

#line 70
                break;
            }
            int reach_0 = x_7 * x_7 + y_3 * y_3;
            if(reach_0 > int(16))
            {
                x_7 = x_7 + int(1);

#line 70
                continue;
            }

#line 78
            float2  place_0 = make_float2 (float(x_7), float(y_3)) * _S32;
            int2  _S33 = sign_0(place_0);

#line 79
            float2  _S34 = make_float2 ((float)_S33.x, (float)_S33.y);

#line 79
            float2  offset_0 = _S34 * floor_0(abs_0(place_0) + make_float2 (0.5f));
            float distance_0 = (F32_sqrt((float(reach_0)))) / 4.0f;

#line 80
            float _S35 = __ldg(&globalParams_0->values_0->edge_0);

#line 80
            float _S36 = __ldg(&globalParams_0->values_0->curve_0);
            float weight_0 = lerp_1(1.0f, _S35, (F32_pow((distance_0), (_S36))));
            int2  _S37 = make_int2 ((int)offset_0.x, (int)offset_0.y);
            float total_2 = total_1 + weight_0;

#line 83
            sum_0 = sum_0 + texel_0(globalParams_0->source_0, center_0 + _S37) * make_float4 (weight_0);

#line 83
            total_1 = total_2;

#line 70
            x_7 = x_7 + int(1);

#line 70
        }

#line 68
        y_3 = y_3 + int(1);

#line 68
        sum_1 = sum_0;

#line 68
        total_0 = total_1;

#line 68
    }

#line 86
    float4  soft_0 = sum_1 / make_float4 (total_0);

#line 86
    bool _S38 = __ldg(&globalParams_0->values_0->hasMatte_0);
    if(_S38)
    {

#line 87
        sum_0 = lerp_0(texel_0(globalParams_0->source_0, center_0), soft_0, make_float4 (texel_0(globalParams_0->matte_0, texelAt_0(globalParams_0->matte_0, 1U, _S25)).w));

#line 87
    }
    else
    {

#line 87
        sum_0 = soft_0;

#line 87
    }



    float _S39 = sum_0.w;

#line 91
    if(_S39 > 0.0f)
    {

#line 91
        float4  _S40 = sum_0;

#line 91
        sum_1 = make_float4 ((float3 {_S40.x, _S40.y, _S40.z} / make_float3 (_S39)).x, (float3 {_S40.x, _S40.y, _S40.z} / make_float3 (_S39)).y, (float3 {_S40.x, _S40.y, _S40.z} / make_float3 (_S39)).z, _S39);

#line 91
    }
    else
    {

#line 91
        sum_1 = _S26;

#line 91
    }

#line 91
    surf2Dwrite<float4 >((sum_1), (globalParams_0->destination_0), ((_S23)).x * 16, ((_S23)).y, SLANG_CUDA_BOUNDARY_MODE);
    return;
}

