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


#line 19 "GripCurves.slang"
struct KernelContext_0
{
    GripTile_0 constant* tile_0;
    texture2d<float, access::sample> source_0;
    sampler bilinear_0;
    texture2d<float, access::sample> curves_0;
    texture2d<float, access::read_write> destination_0;
};


#line 2839 "core.meta.slang"
uint2 gripTileSize_0(KernelContext_0 thread* kernelContext_0)
{

#line 57 "../../../kernels/GripKernel.slang"
    return uint2(uint(kernelContext_0->tile_0->destinationBounds_0.z - kernelContext_0->tile_0->destinationBounds_0.x), uint(kernelContext_0->tile_0->destinationBounds_0.w - kernelContext_0->tile_0->destinationBounds_0.y));
}


#line 57
bool gripInsideTile_0(uint2 _S1, KernelContext_0 thread* kernelContext_1)
{

#line 57
    uint2 _S2 = gripTileSize_0(kernelContext_1);

#line 57
    bool _S3;

#line 65
    if((_S1.x) < (_S2.x))
    {

#line 65
        _S3 = (_S1.y) < (_S2.y);

#line 65
    }
    else
    {

#line 65
        _S3 = false;

#line 65
    }

#line 65
    return _S3;
}


#line 65
float2 gripImagePixel_0(uint2 _S4, KernelContext_0 thread* kernelContext_2)
{

#line 65
    float4 d_0 = kernelContext_2->tile_0->destinationBounds_0;

#line 73
    if(((kernelContext_2->tile_0->reserved_0) & 1U) != 0U)
    {
        return float2(d_0.x + float(_S4.x) + 0.5f, d_0.y + float(_S4.y) + 0.5f);
    }
    return float2(d_0.x + float(_S4.x) + 0.5f, d_0.w - float(_S4.y) - 0.5f);
}


#line 77
float2 gripTexCoord_0(uint _S5, float2 _S6, KernelContext_0 thread* kernelContext_3)
{

#line 92
    if(_S5 >= 16U)
    {
        return float2(0.0f) ;
    }

    return float2(dot(kernelContext_3->tile_0->textures_0[_S5].u_0.xy, _S6) + kernelContext_3->tile_0->textures_0[_S5].u_0.z, dot(kernelContext_3->tile_0->textures_0[_S5].v_0.xy, _S6) + kernelContext_3->tile_0->textures_0[_S5].v_0.z);
}


#line 24 "GripCurves.slang"
[[kernel]] void fxGripKernel(uint3 tid_0 [[thread_position_in_grid]], GripTile_0 constant* tile_1 [[buffer(0)]], texture2d<float, access::sample> source_1 [[texture(0)]], sampler bilinear_1 [[sampler(0)]], texture2d<float, access::sample> curves_1 [[texture(1)]], texture2d<float, access::read_write> destination_1 [[texture(2)]])
{

#line 24
    thread KernelContext_0 kernelContext_4;

#line 24
    (&kernelContext_4)->tile_0 = tile_1;

#line 24
    (&kernelContext_4)->source_0 = source_1;

#line 24
    (&kernelContext_4)->bilinear_0 = bilinear_1;

#line 24
    (&kernelContext_4)->curves_0 = curves_1;

#line 24
    (&kernelContext_4)->destination_0 = destination_1;

    uint2 _S7 = tid_0.xy;

#line 26
    bool _S8 = gripInsideTile_0(_S7, &kernelContext_4);

#line 26
    if(!_S8)
    {
        return;
    }

#line 28
    float2 _S9 = gripImagePixel_0(_S7, &kernelContext_4);

#line 28
    float2 _S10 = gripTexCoord_0(0U, _S9, &kernelContext_4);


    (&kernelContext_4)->destination_0.write(float4((((&kernelContext_4)->curves_0).sample(((&kernelContext_4)->bilinear_0), (float2(0.25f, 0.25f)), level((0.0f)))).x, (((&kernelContext_4)->curves_0).sample(((&kernelContext_4)->bilinear_0), (float2(0.25f, 0.75f)), level((0.0f)))).x, (((&kernelContext_4)->source_0).sample(((&kernelContext_4)->bilinear_0), (_S10), level((0.0f)))).z, 1.0f),_S7);
    return;
}

