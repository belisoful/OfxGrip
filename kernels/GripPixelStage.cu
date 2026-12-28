#include "slang-cuda-prelude.h"


#line 25 "GripPixelStage.slang"
struct GripStageUniforms_0
{
    float4  channels_0;
    float mix_0;
    int operation_0;
    int masked_0;
    int invertMask_0;
    int imageAlpha_0;
    int originalAlpha_0;
    int maskAlpha_0;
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


#line 52 "GripPixelStage.slang"
struct GlobalParams_0
{
    GripStageUniforms_0* uniforms_0;
    GripTile_0* tile_0;
    CUtexObject image_0;
    CUtexObject original_0;
    CUtexObject mask_0;
    CUsurfObject destination_0;
    SamplerState bilinear_0;
};


#line 52
extern "C" __constant__ GlobalParams_0 SLANG_globalParams;
#define globalParams_0 (&SLANG_globalParams)

#line 9341 "hlsl.meta.slang"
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


#line 65 "GripPixelStage.slang"
static __device__ GripTileMap_0 slang_ldg_0(GripTileMap_0 * ptr_0)
{

#line 65
    float4  _S1 = __ldg(&ptr_0->u_0);

#line 65
    float4  _S2 = __ldg(&ptr_0->v_0);

#line 65
    GripTileMap_0 _S3 = { _S1, _S2 };

#line 65
    return _S3;
}


#line 46
static __device__ float4  gripStageTexel_0(CUtexObject texture_0, float2  uv_0, int alphaOnly_0)
{
    float _S4 = uv_0.x;

#line 48
    bool _S5;

#line 48
    if(_S4 < 0.0f)
    {

#line 48
        _S5 = true;

#line 48
    }
    else
    {

#line 48
        _S5 = (uv_0.y) < 0.0f;

#line 48
    }

#line 48
    if(_S5)
    {

#line 48
        _S5 = true;

#line 48
    }
    else
    {

#line 48
        _S5 = _S4 > 1.0f;

#line 48
    }

#line 48
    if(_S5)
    {

#line 48
        _S5 = true;

#line 48
    }
    else
    {

#line 48
        _S5 = (uv_0.y) > 1.0f;

#line 48
    }

#line 48
    if(_S5)
    {
        return make_float4 (0.0f);
    }
    float4  texel_0 = (tex2DLod<float4 >((texture_0), ((uv_0)).x, ((uv_0)).y, ((0.0f))));

#line 52
    float4  _S6;
    if(alphaOnly_0 != int(0))
    {

#line 53
        _S6 = make_float4 (0.0f, 0.0f, 0.0f, texel_0.x);

#line 53
    }
    else
    {

#line 53
        _S6 = texel_0;

#line 53
    }

#line 53
    return _S6;
}


#line 2840 "core.meta.slang"
static __device__ uint2  gripTileSize_0()
{

#line 2840
    float4  _S7 = __ldg(&globalParams_0->tile_0->destinationBounds_0);

#line 57 "GripKernel.slang"
    return make_uint2 (uint(_S7.z - _S7.x), uint(_S7.w - _S7.y));
}


#line 57
static __device__ bool gripInsideTile_0(uint2  _S8)
{

#line 57
    uint2  _S9 = gripTileSize_0();

#line 57
    bool _S10;

#line 65
    if((_S8.x) < (_S9.x))
    {

#line 65
        _S10 = (_S8.y) < (_S9.y);

#line 65
    }
    else
    {

#line 65
        _S10 = false;

#line 65
    }

#line 65
    return _S10;
}


#line 65
static __device__ float2  gripImagePixel_0(uint2  _S11)
{

#line 65
    float4  _S12 = __ldg(&globalParams_0->tile_0->destinationBounds_0);

#line 65
    uint _S13 = __ldg(&globalParams_0->tile_0->reserved_0);

#line 73
    if((_S13 & 1U) != 0U)
    {
        return make_float2 (_S12.x + float(_S11.x) + 0.5f, _S12.y + float(_S11.y) + 0.5f);
    }
    return make_float2 (_S12.x + float(_S11.x) + 0.5f, _S12.w - float(_S11.y) - 0.5f);
}


#line 77
static __device__ float2  gripTexCoord_0(uint _S14, float2  _S15)
{

#line 92
    if(_S14 >= 16U)
    {
        return make_float2 (0.0f);
    }

#line 94
    GripTileMap_0 _S16 = slang_ldg_0(&globalParams_0->tile_0->textures_0[_S14]);

#line 94
    float4  _S17 = _S16.u_0;

#line 94
    float4  _S18 = _S16.v_0;


    return make_float2 (dot_0(float2 {_S17.x, _S17.y}, _S15) + _S16.u_0.z, dot_0(float2 {_S18.x, _S18.y}, _S15) + _S16.v_0.z);
}


#line 58 "GripPixelStage.slang"
extern "C" __global__ void gripPixelStage()
{

#line 58
    uint3  _S19 = blockIdx * blockDim + threadIdx;

    uint2  _S20 = uint2 {_S19.x, _S19.y};

#line 60
    bool _S21 = gripInsideTile_0(_S20);

#line 60
    if(!_S21)
    {
        return;
    }

#line 62
    float2  _S22 = gripImagePixel_0(_S20);

#line 62
    float2  _S23 = gripTexCoord_0(0U, _S22);

#line 62
    int _S24 = __ldg(&globalParams_0->uniforms_0->imageAlpha_0);


    float4  color_0 = gripStageTexel_0(globalParams_0->image_0, _S23, _S24);

#line 65
    int _S25 = __ldg(&globalParams_0->uniforms_0->operation_0);
    if(_S25 == int(1))
    {

#line 66
        float4  _S26 = color_0;

        float3  _S27 = float3 {_S26.x, _S26.y, _S26.z} * make_float3 (color_0.w);

#line 68
        color_0.x = _S27.x;
        color_0.y = _S27.y;
        color_0.z = _S27.z;

#line 66
    }
    else
    {

#line 66
        int _S28 = __ldg(&globalParams_0->uniforms_0->operation_0);



        if(_S28 == int(2))
        {

#line 70
            float3  _S29;

            if((color_0.w) > 0.0f)
            {

#line 72
                float4  _S30 = color_0;

#line 72
                _S29 = float3 {_S30.x, _S30.y, _S30.z} / make_float3 (color_0.w);

#line 72
            }
            else
            {

#line 72
                float4  _S31 = color_0;

#line 72
                _S29 = float3 {_S31.x, _S31.y, _S31.z};

#line 72
            }

#line 72
            float3  _S32 = _S29;

#line 72
            color_0.x = _S32.x;
            color_0.y = _S32.y;
            color_0.z = _S32.z;

#line 70
        }
        else
        {

#line 70
            int _S33 = __ldg(&globalParams_0->uniforms_0->operation_0);



            if(_S33 >= int(3))
            {

#line 74
                float2  _S34 = gripTexCoord_0(1U, _S22);

#line 74
                int _S35 = __ldg(&globalParams_0->uniforms_0->originalAlpha_0);

                float4  before_0 = gripStageTexel_0(globalParams_0->original_0, _S34, _S35);

#line 76
                float _S36 = __ldg(&globalParams_0->uniforms_0->mix_0);

#line 76
                int _S37 = __ldg(&globalParams_0->uniforms_0->masked_0);

#line 76
                float amount_0;

                if(_S37 != int(0))
                {

#line 78
                    float2  _S38 = gripTexCoord_0(2U, _S22);

#line 78
                    int _S39 = __ldg(&globalParams_0->uniforms_0->maskAlpha_0);

                    float cover_0 = clamp_0(gripStageTexel_0(globalParams_0->mask_0, _S38, _S39).w, 0.0f, 1.0f);

#line 80
                    int _S40 = __ldg(&globalParams_0->uniforms_0->invertMask_0);
                    if(_S40 != int(0))
                    {

#line 81
                        amount_0 = 1.0f - cover_0;

#line 81
                    }
                    else
                    {

#line 81
                        amount_0 = cover_0;

#line 81
                    }

#line 81
                    amount_0 = _S36 * amount_0;

#line 78
                }
                else
                {

#line 78
                    amount_0 = _S36;

#line 78
                }

#line 78
                int _S41 = __ldg(&globalParams_0->uniforms_0->operation_0);

#line 83
                if(_S41 == int(3))
                {

#line 83
                    float4  _S42 = __ldg(&globalParams_0->uniforms_0->channels_0);


                    float4  weight_0 = make_float4 (amount_0) * _S42;

                    color_0 = _slang_select(weight_0 == make_float4 (0.0f), before_0,_slang_select(weight_0 == make_float4 (1.0f), color_0,before_0 + (color_0 - before_0) * weight_0));

#line 83
                }
                else
                {

#line 92
                    color_0 = color_0 * make_float4 (amount_0) + before_0 * make_float4 (1.0f - color_0.w * amount_0);

#line 83
                }

#line 74
            }

#line 70
        }

#line 66
    }

#line 66
    int _S43 = __ldg(&globalParams_0->uniforms_0->operation_0);

#line 66
    int alphaOnly_1;

#line 96
    if(_S43 == int(4))
    {

#line 96
        int _S44 = __ldg(&globalParams_0->uniforms_0->originalAlpha_0);

#line 96
        alphaOnly_1 = _S44;

#line 96
    }
    else
    {

#line 96
        int _S45 = __ldg(&globalParams_0->uniforms_0->imageAlpha_0);

#line 96
        alphaOnly_1 = _S45;

#line 96
    }

#line 96
    float4  _S46;
    if(alphaOnly_1 != int(0))
    {

#line 97
        _S46 = make_float4 (color_0.w);

#line 97
    }
    else
    {

#line 97
        _S46 = color_0;

#line 97
    }

#line 97
    surf2Dwrite<float4 >((_S46), (globalParams_0->destination_0), ((_S20)).x * 16, ((_S20)).y, SLANG_CUDA_BOUNDARY_MODE);
    return;
}

