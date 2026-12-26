#include "slang-cuda-prelude.h"


#line 24 "GripInspect.slang"
struct InspectValues_0
{
    float radius_0;
    float gain_0;
    float2  center_0;
    bool invert_0;
    uint count_0;
    __half level_0;
    short small_0;
    uchar byte_0;
    float unbound_0;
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


#line 48 "GripInspect.slang"
struct GlobalParams_0
{
    InspectValues_0* values_0;
    GripTile_0* tile_0;
    CUtexObject first_0;
    CUtexObject second_0;
    CUtexObject ramp_0;
    CUtexObject mask_0;
    CUsurfObject destination_0;
    SamplerState bilinear_0;
    int MODE_0;
    int TAPS_0;
    float FILL_0;
};


#line 48
extern "C" __constant__ GlobalParams_0 SLANG_globalParams;
#define globalParams_0 (&SLANG_globalParams)

#line 13204 "hlsl.meta.slang"
static __device__ float2  max_0(float2  x_0, float2  y_0)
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
        *_slang_vector_get_element_ptr(&result_0, i_0) = (F32_max((_slang_vector_get_element(x_0, i_0)), (_slang_vector_get_element(y_0, i_0))));

#line 7575
        i_0 = i_0 + int(1);

#line 7575
    }

#line 7575
    return result_0;
}


#line 10374
static __device__ float dot_0(float2  x_1, float2  y_1)
{

#line 10401
    return x_1.x * y_1.x + x_1.y * y_1.y;
}


#line 61 "GripInspect.slang"
static __device__ GripTileMap_0 slang_ldg_0(GripTileMap_0 * ptr_0)
{

#line 61
    float4  _S1 = __ldg(&ptr_0->u_0);

#line 61
    float4  _S2 = __ldg(&ptr_0->v_0);

#line 61
    GripTileMap_0 _S3 = { _S1, _S2 };

#line 61
    return _S3;
}


#line 2840 "core.meta.slang"
static __device__ uint2  gripTileSize_0()
{

#line 2840
    float4  _S4 = __ldg(&globalParams_0->tile_0->destinationBounds_0);

#line 57 "../../../kernels/GripKernel.slang"
    return make_uint2 (uint(_S4.z - _S4.x), uint(_S4.w - _S4.y));
}


#line 57
static __device__ bool gripInsideTile_0(uint2  _S5)
{

#line 57
    uint2  _S6 = gripTileSize_0();

#line 57
    bool _S7;

#line 65
    if((_S5.x) < (_S6.x))
    {

#line 65
        _S7 = (_S5.y) < (_S6.y);

#line 65
    }
    else
    {

#line 65
        _S7 = false;

#line 65
    }

#line 65
    return _S7;
}


#line 65
static __device__ float2  gripImagePixel_0(uint2  _S8)
{

#line 65
    float4  _S9 = __ldg(&globalParams_0->tile_0->destinationBounds_0);

#line 65
    uint _S10 = __ldg(&globalParams_0->tile_0->reserved_0);

#line 73
    if((_S10 & 1U) != 0U)
    {
        return make_float2 (_S9.x + float(_S8.x) + 0.5f, _S9.y + float(_S8.y) + 0.5f);
    }
    return make_float2 (_S9.x + float(_S8.x) + 0.5f, _S9.w - float(_S8.y) - 0.5f);
}


#line 77
static __device__ float2  gripTexCoord_0(uint _S11, float2  _S12)
{

#line 92
    if(_S11 >= 16U)
    {
        return make_float2 (0.0f);
    }

#line 94
    GripTileMap_0 _S13 = slang_ldg_0(&globalParams_0->tile_0->textures_0[_S11]);

#line 94
    float4  _S14 = _S13.u_0;

#line 94
    float4  _S15 = _S13.v_0;


    return make_float2 (dot_0(float2 {_S14.x, _S14.y}, _S12) + _S13.u_0.z, dot_0(float2 {_S15.x, _S15.y}, _S12) + _S13.v_0.z);
}


#line 97
static __device__ float2  gripImageCoord_0(float2  _S16)
{

#line 97
    float4  _S17 = __ldg(&globalParams_0->tile_0->imageBounds_0);

#line 85
    float2  _S18 = float2 {_S17.x, _S17.y};

#line 85
    return (_S16 - _S18) / max_0(float2 {_S17.z, _S17.w} - _S18, make_float2 (1.0f));
}


#line 54 "GripInspect.slang"
extern "C" __global__ void fxGripKernel()
{

#line 54
    uint3  _S19 = blockIdx * blockDim + threadIdx;

    uint2  _S20 = uint2 {_S19.x, _S19.y};

#line 56
    bool _S21 = gripInsideTile_0(_S20);

#line 56
    if(!_S21)
    {
        return;
    }

#line 58
    float2  _S22 = gripImagePixel_0(_S20);

#line 58
    float4  result_1;



    switch(globalParams_0->MODE_0)
    {
    case int(1):
        {

#line 62
            float2  _S23 = __ldg(&globalParams_0->tile_0->pixelScale_0);

#line 62
            result_1 = make_float4 (_S22.x, _S22.y, _S23.x, _S23.y);



            break;
        }
    case int(2):
        {

#line 66
            float2  _S24 = gripTexCoord_0(0U, _S22);

#line 66
            float2  _S25 = gripTexCoord_0(1U, _S22);

#line 66
            result_1 = make_float4 (_S24.x, _S24.y, _S25.x, _S25.y);


            break;
        }
    case int(3):
        {

#line 69
            float2  _S26 = gripTexCoord_0(0U, _S22);

            float4  _S27 = (tex2DLod<float4 >((globalParams_0->first_0), ((_S26)).x, ((_S26)).y, ((0.0f))));

#line 71
            float2  _S28 = gripTexCoord_0(1U, _S22);

#line 71
            result_1 = _S27 - (tex2DLod<float4 >((globalParams_0->second_0), ((_S28)).x, ((_S28)).y, ((0.0f))));

            break;
        }
    case int(4):
        {

#line 73
            float2  _S29 = __ldg(&globalParams_0->values_0->center_0);

#line 73
            bool _S30 = __ldg(&globalParams_0->values_0->invert_0);

            float _S31 = float(_S30);

#line 75
            uint _S32 = __ldg(&globalParams_0->values_0->count_0);

#line 75
            result_1 = make_float4 (_S29.x, _S29.y, _S31, float(_S32));
            break;
        }
    case int(5):
        {

#line 76
            __half _S33 = __ldg(&globalParams_0->values_0->level_0);

            float _S34 = float(_S33);

#line 78
            short _S35 = __ldg(&globalParams_0->values_0->small_0);

#line 78
            float _S36 = float(_S35);

#line 78
            uchar _S37 = __ldg(&globalParams_0->values_0->byte_0);

#line 78
            float _S38 = float(_S37);

#line 78
            float _S39 = __ldg(&globalParams_0->values_0->unbound_0);

#line 78
            result_1 = make_float4 (_S34, _S36, _S38, _S39);
            break;
        }
    case int(6):
        {

#line 79
            float2  _S40 = gripTexCoord_0(3U, _S22);

            float4  _S41 = (tex2DLod<float4 >((globalParams_0->mask_0), ((_S40)).x, ((_S40)).y, ((0.0f))));

#line 81
            float2  _S42 = float2 {_S41.x, _S41.y};
            int3  _S43 = make_int3 (int(2), int(0), int(0));

#line 82
            float _S44 = (tex2Dfetch_int<float4 >((globalParams_0->ramp_0), ((_S43)).x, ((_S43)).y, ((_S43)).z)).z;

#line 82
            uint _S45 = __ldg(&globalParams_0->tile_0->textureCount_0);

#line 82
            result_1 = make_float4 (_S42.x, _S42.y, _S44, float(_S45));
            break;
        }
    case int(7):
        {

#line 83
            float2  _S46 = gripTexCoord_0(0U, _S22);


            float4  color_0 = (tex2DLod<float4 >((globalParams_0->first_0), ((_S46)).x, ((_S46)).y, ((0.0f))));

#line 86
            result_1 = make_float4 (color_0.x, 0.0f, 0.0f, color_0.w);

            break;
        }
    case int(8):
        {

#line 88
            result_1 = make_float4 (globalParams_0->FILL_0);



            break;
        }
    case int(9):
        {

#line 92
            float2  _S47 = gripImageCoord_0(_S22);

#line 92
            float4  _S48 = __ldg(&globalParams_0->tile_0->imageBounds_0);

            float2  _S49 = float2 {_S48.z, _S48.w};

#line 94
            float4  _S50 = __ldg(&globalParams_0->tile_0->imageBounds_0);

#line 94
            result_1 = make_float4 (_S47.x, _S47.y, (_S49 - float2 {_S50.x, _S50.y}).x, (_S49 - float2 {_S50.x, _S50.y}).y);
            break;
        }
    default:
        {

#line 95
            float _S51 = __ldg(&globalParams_0->values_0->radius_0);

#line 95
            float _S52 = __ldg(&globalParams_0->values_0->gain_0);

#line 95
            result_1 = make_float4 (_S51, _S52, float(globalParams_0->TAPS_0), 1.0f);


            break;
        }
    }

#line 100
    surf2Dwrite<float4 >((result_1), (globalParams_0->destination_0), ((_S20)).x * 16, ((_S20)).y, SLANG_CUDA_BOUNDARY_MODE);
    return;
}

