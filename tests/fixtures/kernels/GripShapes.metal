#include <metal_stdlib>
#include <metal_math>
#include <metal_texture>
using namespace metal;

#line 102 "../../../kernels/GripKernel.slang"
float gripRect_0(float2 imagePixel_0, float2 corner_0, float2 oppositeCorner_0)
{

#line 102
    float2 _S1 = float2(0.5f) ;



    float2 overlap_0 = max(min(imagePixel_0 + _S1, max(corner_0, oppositeCorner_0)) - max(imagePixel_0 - _S1, min(corner_0, oppositeCorner_0)), float2(0.0f) );
    return overlap_0.x * overlap_0.y;
}



float gripEllipse_0(float2 imagePixel_1, float2 center_0, float2 radii_0)
{
    float2 r_0 = max(radii_0, float2(0.00100000004749745f) );
    float2 unit_0 = (imagePixel_1 - center_0) / r_0;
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


float gripCircle_0(float2 imagePixel_2, float2 center_1, float radius_0)
{
    return gripEllipse_0(imagePixel_2, center_1, float2(radius_0) );
}


#line 30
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


#line 12 "GripShapes.slang"
struct ShapeValues_0
{
    float2 center_2;
    float2 radii_1;
};



struct KernelContext_0
{
    GripTile_0 constant* tile_0;
    ShapeValues_0 constant* values_0;
    texture2d<float, access::read_write> destination_0;
};


#line 2839 "core.meta.slang"
uint2 gripTileSize_0(KernelContext_0 thread* kernelContext_0)
{

#line 57 "../../../kernels/GripKernel.slang"
    return uint2(uint(kernelContext_0->tile_0->destinationBounds_0.z - kernelContext_0->tile_0->destinationBounds_0.x), uint(kernelContext_0->tile_0->destinationBounds_0.w - kernelContext_0->tile_0->destinationBounds_0.y));
}


#line 57
bool gripInsideTile_0(uint2 _S2, KernelContext_0 thread* kernelContext_1)
{

#line 57
    uint2 _S3 = gripTileSize_0(kernelContext_1);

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
float2 gripImagePixel_0(uint2 _S5, KernelContext_0 thread* kernelContext_2)
{

#line 65
    float4 d_0 = kernelContext_2->tile_0->destinationBounds_0;

#line 73
    if(((kernelContext_2->tile_0->reserved_0) & 1U) != 0U)
    {
        return float2(d_0.x + float(_S5.x) + 0.5f, d_0.y + float(_S5.y) + 0.5f);
    }
    return float2(d_0.x + float(_S5.x) + 0.5f, d_0.w - float(_S5.y) - 0.5f);
}


#line 26 "GripShapes.slang"
[[kernel]] void fxGripKernel(uint3 tid_0 [[thread_position_in_grid]], GripTile_0 constant* tile_1 [[buffer(1)]], ShapeValues_0 constant* values_1 [[buffer(0)]], texture2d<float, access::read_write> destination_1 [[texture(0)]])
{

#line 26
    thread KernelContext_0 kernelContext_3;

#line 26
    (&kernelContext_3)->tile_0 = tile_1;

#line 26
    (&kernelContext_3)->values_0 = values_1;

#line 26
    (&kernelContext_3)->destination_0 = destination_1;

    uint2 _S6 = tid_0.xy;

#line 28
    bool _S7 = gripInsideTile_0(_S6, &kernelContext_3);

#line 28
    if(!_S7)
    {
        return;
    }

#line 30
    float2 _S8 = gripImagePixel_0(_S6, &kernelContext_3);


    (&kernelContext_3)->destination_0.write(float4(gripRect_0(_S8, (&kernelContext_3)->values_0->center_2, (&kernelContext_3)->values_0->radii_1), gripCircle_0(_S8, (&kernelContext_3)->values_0->center_2, (&kernelContext_3)->values_0->radii_1.y), gripEllipse_0(_S8, (&kernelContext_3)->values_0->center_2, (&kernelContext_3)->values_0->radii_1), 1.0f),_S6);


    return;
}

