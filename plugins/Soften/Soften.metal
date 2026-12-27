#include <metal_stdlib>
#include <metal_math>
#include <metal_texture>
using namespace metal;

#line 30 "../../kernels/GripKernel.slang"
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


#line 14 "Soften.slang"
struct SoftenValues_0
{
    float radius_0;
    float edge_0;
    float curve_0;
    bool hasMatte_0;
};


#line 5423 "hlsl.meta.slang"
struct KernelContext_0
{
    GripTile_0 constant* tile_0;
    texture2d<float, access::sample> source_0;
    SoftenValues_0 constant* values_0;
    texture2d<float, access::sample> matte_0;
    texture2d<float, access::read_write> destination_0;
};


#line 484 "core"
float2 gripTexCoord_0(uint _S1, float2 _S2, KernelContext_0 thread* kernelContext_0)
{

#line 92 "../../kernels/GripKernel.slang"
    if(_S1 >= 16U)
    {
        return float2(0.0f) ;
    }

    return float2(dot(kernelContext_0->tile_0->textures_0[_S1].u_0.xy, _S2) + kernelContext_0->tile_0->textures_0[_S1].u_0.z, dot(kernelContext_0->tile_0->textures_0[_S1].v_0.xy, _S2) + kernelContext_0->tile_0->textures_0[_S1].v_0.z);
}


#line 32 "Soften.slang"
int2 texelAt_0(texture2d<float, access::sample> image_0, uint index_0, float2 imagePixel_0, KernelContext_0 thread* kernelContext_1)
{
    thread uint width_0;

#line 34
    thread uint height_0;
    (*((&width_0)) = (image_0).get_width(0)),(*((&height_0)) = (image_0).get_height(0));

#line 35
    float2 _S3 = gripTexCoord_0(index_0, imagePixel_0, kernelContext_1);
    return int2(floor(_S3 * float2(float(width_0), float(height_0))));
}


float4 texel_0(texture2d<float, access::sample> image_1, int2 at_0)
{
    thread uint width_1;

#line 42
    thread uint height_1;
    (*((&width_1)) = (image_1).get_width(0)),(*((&height_1)) = (image_1).get_height(0));

#line 43
    bool _S4;
    if(any(at_0 < (int2(int(0)) )))
    {

#line 44
        _S4 = true;

#line 44
    }
    else
    {

#line 44
        _S4 = (at_0.x) >= int(width_1);

#line 44
    }

#line 44
    if(_S4)
    {

#line 44
        _S4 = true;

#line 44
    }
    else
    {

#line 44
        _S4 = (at_0.y) >= int(height_1);

#line 44
    }

#line 44
    if(_S4)
    {
        return float4(0.0f) ;
    }
    int3 _S5 = int3(at_0, int(0));

#line 48
    float4 color_0 = ((image_1).read(vec<uint,2>(((_S5)).xy), uint(((_S5)).z)));
    float _S6 = color_0.w;

#line 49
    return float4(color_0.xyz * float3(_S6) , _S6);
}


#line 2839 "core.meta.slang"
uint2 gripTileSize_0(KernelContext_0 thread* kernelContext_2)
{

#line 57 "../../kernels/GripKernel.slang"
    return uint2(uint(kernelContext_2->tile_0->destinationBounds_0.z - kernelContext_2->tile_0->destinationBounds_0.x), uint(kernelContext_2->tile_0->destinationBounds_0.w - kernelContext_2->tile_0->destinationBounds_0.y));
}


#line 57
bool gripInsideTile_0(uint2 _S7, KernelContext_0 thread* kernelContext_3)
{

#line 57
    uint2 _S8 = gripTileSize_0(kernelContext_3);

#line 57
    bool _S9;

#line 65
    if((_S7.x) < (_S8.x))
    {

#line 65
        _S9 = (_S7.y) < (_S8.y);

#line 65
    }
    else
    {

#line 65
        _S9 = false;

#line 65
    }

#line 65
    return _S9;
}


#line 65
float2 gripImagePixel_0(uint2 _S10, KernelContext_0 thread* kernelContext_4)
{

#line 65
    float4 d_0 = kernelContext_4->tile_0->destinationBounds_0;

#line 73
    if(((kernelContext_4->tile_0->reserved_0) & 1U) != 0U)
    {
        return float2(d_0.x + float(_S10.x) + 0.5f, d_0.y + float(_S10.y) + 0.5f);
    }
    return float2(d_0.x + float(_S10.x) + 0.5f, d_0.w - float(_S10.y) - 0.5f);
}


#line 56 "Soften.slang"
[[kernel]] void fxGripKernel(uint3 tid_0 [[thread_position_in_grid]], GripTile_0 constant* tile_1 [[buffer(1)]], texture2d<float, access::sample> source_1 [[texture(0)]], SoftenValues_0 constant* values_1 [[buffer(0)]], texture2d<float, access::sample> matte_1 [[texture(1)]], texture2d<float, access::read_write> destination_1 [[texture(2)]])
{

#line 56
    float4 sum_0;

#line 56
    thread KernelContext_0 kernelContext_5;

#line 56
    (&kernelContext_5)->tile_0 = tile_1;

#line 56
    (&kernelContext_5)->source_0 = source_1;

#line 56
    (&kernelContext_5)->values_0 = values_1;

#line 56
    (&kernelContext_5)->matte_0 = matte_1;

#line 56
    (&kernelContext_5)->destination_0 = destination_1;

    uint2 _S11 = tid_0.xy;

#line 58
    bool _S12 = gripInsideTile_0(_S11, &kernelContext_5);

#line 58
    if(!_S12)
    {
        return;
    }

#line 60
    float2 _S13 = gripImagePixel_0(_S11, &kernelContext_5);

#line 60
    int2 _S14 = texelAt_0((&kernelContext_5)->source_0, 0U, _S13, &kernelContext_5);



    float4 _S15 = float4(0.0f) ;


    float2 _S16 = float2(1.0f, (&kernelContext_5)->tile_0->pixelScale_0.y / (&kernelContext_5)->tile_0->pixelScale_0.x) * float2(((&kernelContext_5)->values_0->radius_0 / 4.0f)) ;

#line 67
    int y_0 = int(-4);

#line 67
    float4 sum_1 = _S15;

#line 67
    float total_0 = 0.0f;
    for(;;)
    {

#line 68
        if(y_0 <= int(4))
        {
        }
        else
        {

#line 68
            break;
        }

#line 68
        int x_0 = int(-4);

#line 68
        sum_0 = sum_1;

#line 68
        float total_1 = total_0;

        for(;;)
        {

#line 70
            if(x_0 <= int(4))
            {
            }
            else
            {

#line 70
                break;
            }
            int reach_0 = x_0 * x_0 + y_0 * y_0;
            if(reach_0 > int(16))
            {
                x_0 = x_0 + int(1);

#line 70
                continue;
            }

#line 78
            float2 place_0 = float2(float(x_0), float(y_0)) * _S16;


            float weight_0 = mix(1.0f, (&kernelContext_5)->values_0->edge_0, pow(sqrt(float(reach_0)) / 4.0f, (&kernelContext_5)->values_0->curve_0));

            float total_2 = total_1 + weight_0;

#line 83
            sum_0 = sum_0 + texel_0((&kernelContext_5)->source_0, _S14 + int2(float2((vec<int,2>(sign((place_0))))) * floor(abs(place_0) + float2(0.5f) ))) * float4(weight_0) ;

#line 83
            total_1 = total_2;

#line 70
            x_0 = x_0 + int(1);

#line 70
        }

#line 68
        y_0 = y_0 + int(1);

#line 68
        sum_1 = sum_0;

#line 68
        total_0 = total_1;

#line 68
    }

#line 86
    float4 soft_0 = sum_1 / float4(total_0) ;
    if((&kernelContext_5)->values_0->hasMatte_0)
    {
        float4 _S17 = texel_0((&kernelContext_5)->source_0, _S14);

#line 89
        int2 _S18 = texelAt_0((&kernelContext_5)->matte_0, 1U, _S13, &kernelContext_5);

#line 89
        sum_0 = mix(_S17, soft_0, float4(texel_0((&kernelContext_5)->matte_0, _S18).w) );

#line 87
    }
    else
    {

#line 87
        sum_0 = soft_0;

#line 87
    }



    float _S19 = sum_0.w;

#line 91
    if(_S19 > 0.0f)
    {

#line 91
        sum_1 = float4(sum_0.xyz / float3(_S19) , _S19);

#line 91
    }
    else
    {

#line 91
        sum_1 = _S15;

#line 91
    }

#line 91
    (&kernelContext_5)->destination_0.write(sum_1,_S11);
    return;
}

