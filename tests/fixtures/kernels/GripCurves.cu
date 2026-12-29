#include "slang-cuda-prelude.h"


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


#line 30 "GripCurves.slang"
struct GlobalParams_0
{
    GripTile_0* tile_0;
    CUtexObject source_0;
    CUtexObject curves_0;
    CUsurfObject destination_0;
    SamplerState bilinear_0;
};


#line 30
extern "C" __constant__ GlobalParams_0 SLANG_globalParams;
#define globalParams_0 (&SLANG_globalParams)

#line 10374 "hlsl.meta.slang"
static __device__ float dot_0(float2  x_0, float2  y_0)
{

#line 10401
    return x_0.x * y_0.x + x_0.y * y_0.y;
}


#line 10401
static __device__ GripTileMap_0 slang_ldg_0(GripTileMap_0 * ptr_0)
{

#line 10401
    float4  _S1 = __ldg(&ptr_0->u_0);

#line 10401
    float4  _S2 = __ldg(&ptr_0->v_0);

#line 10401
    GripTileMap_0 _S3 = { _S1, _S2 };

#line 10401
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


#line 24 "GripCurves.slang"
extern "C" __global__ void fxGripKernel()
{

#line 24
    uint3  _S16 = blockIdx * blockDim + threadIdx;

    uint2  _S17 = uint2 {_S16.x, _S16.y};

#line 26
    bool _S18 = gripInsideTile_0(_S17);

#line 26
    if(!_S18)
    {
        return;
    }

#line 28
    float2  _S19 = gripImagePixel_0(_S17);

#line 28
    float2  _S20 = gripTexCoord_0(0U, _S19);


    float2  _S21 = make_float2 (0.25f, 0.25f);

#line 31
    float2  _S22 = make_float2 (0.25f, 0.75f);

#line 31
    surf2Dwrite<float4 >((make_float4 ((tex2DLod<float4 >((globalParams_0->curves_0), ((_S21)).x, ((_S21)).y, ((0.0f)))).x, (tex2DLod<float4 >((globalParams_0->curves_0), ((_S22)).x, ((_S22)).y, ((0.0f)))).x, (tex2DLod<float4 >((globalParams_0->source_0), ((_S20)).x, ((_S20)).y, ((0.0f)))).z, 1.0f)), (globalParams_0->destination_0), ((_S17)).x * 16, ((_S17)).y, SLANG_CUDA_BOUNDARY_MODE);
    return;
}

