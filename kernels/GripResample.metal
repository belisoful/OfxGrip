#include <metal_stdlib>
#include <metal_math>
#include <metal_texture>
using namespace metal;

#line 30 "GripKernel.slang"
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


#line 24 "GripResample.slang"
struct GripResampleUniforms_0
{
    float4 row0_0;
    float4 row1_0;
    float4 row2_0;
    float4 bounds_0;
    int filterMode_0;
    int grid_0;
    int imageAlpha_0;
};


#line 5423 "hlsl.meta.slang"
struct KernelContext_0
{
    GripTile_0 constant* tile_0;
    GripResampleUniforms_0 constant* uniforms_0;
    texture2d<float, access::sample> image_0;
    sampler bilinear_0;
    texture2d<float, access::read_write> destination_0;
};


#line 5423
float2 gripTexCoord_0(uint _S1, float2 _S2, KernelContext_0 thread* kernelContext_0)
{

#line 92 "GripKernel.slang"
    if(_S1 >= 16U)
    {
        return float2(0.0f) ;
    }

    return float2(dot(kernelContext_0->tile_0->textures_0[_S1].u_0.xy, _S2) + kernelContext_0->tile_0->textures_0[_S1].u_0.z, dot(kernelContext_0->tile_0->textures_0[_S1].v_0.xy, _S2) + kernelContext_0->tile_0->textures_0[_S1].v_0.z);
}


#line 42 "GripResample.slang"
float4 gripResampleTexel_0(float2 cell_0, KernelContext_0 thread* kernelContext_1)
{
    float _S3 = cell_0.x;

#line 44
    bool _S4;

#line 44
    if(_S3 < (kernelContext_1->uniforms_0->bounds_0.x))
    {

#line 44
        _S4 = true;

#line 44
    }
    else
    {

#line 44
        _S4 = (cell_0.y) < (kernelContext_1->uniforms_0->bounds_0.y);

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
        _S4 = _S3 >= (kernelContext_1->uniforms_0->bounds_0.z);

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
        _S4 = (cell_0.y) >= (kernelContext_1->uniforms_0->bounds_0.w);

#line 44
    }

#line 44
    if(_S4)
    {
        return float4(0.0f) ;
    }

#line 46
    float2 _S5 = gripTexCoord_0(0U, cell_0 + float2(0.5f) , kernelContext_1);

    return ((kernelContext_1->image_0).sample((kernelContext_1->bilinear_0), (_S5), level((0.0f))));
}


float4 gripCubicWeights_0(float t_0)
{
    float t2_0 = t_0 * t_0;
    float t3_0 = t2_0 * t_0;
    float _S6 = 0.5f * t_0;

#line 56
    return float4(-0.5f * t3_0 + t2_0 - _S6, 1.5f * t3_0 - 2.5f * t2_0 + 1.0f, -1.5f * t3_0 + 2.0f * t2_0 + _S6, 0.5f * t3_0 - 0.5f * t2_0);
}

float4 gripResampleAt_0(float2 position_0, KernelContext_0 thread* kernelContext_2)
{
    if((kernelContext_2->uniforms_0->filterMode_0) == int(0))
    {

#line 61
        float4 _S7 = gripResampleTexel_0(floor(position_0), kernelContext_2);

        return _S7;
    }
    float2 _S8 = position_0 - float2(0.5f) ;

#line 65
    float2 base_0 = floor(_S8);
    float2 t_1 = _S8 - base_0;
    if((kernelContext_2->uniforms_0->filterMode_0) == int(1))
    {

#line 67
        float4 _S9 = gripResampleTexel_0(base_0, kernelContext_2);

#line 67
        float4 _S10 = gripResampleTexel_0(base_0 + float2(1.0f, 0.0f), kernelContext_2);

        float4 _S11 = float4(t_1.x) ;

#line 69
        float4 low_0 = mix(_S9, _S10, _S11);

#line 69
        float4 _S12 = gripResampleTexel_0(base_0 + float2(0.0f, 1.0f), kernelContext_2);

#line 69
        float4 _S13 = gripResampleTexel_0(base_0 + float2(1.0f, 1.0f), kernelContext_2);

        return mix(low_0, mix(_S12, _S13, _S11), float4(t_1.y) );
    }
    float4 _S14 = gripCubicWeights_0(t_1.x);
    float4 _S15 = gripCubicWeights_0(t_1.y);
    float4 _S16 = float4(0.0f) ;

#line 75
    int j_0 = int(0);

#line 75
    float4 sum_0 = _S16;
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
        int i_0 = int(0);

        for(;;)
        {

#line 78
            if(i_0 < int(4))
            {
            }
            else
            {

#line 78
                break;
            }

#line 78
            float4 _S17 = gripResampleTexel_0(base_0 + float2(float(i_0) - 1.0f, float(j_0) - 1.0f), kernelContext_2);

            float4 sum_1 = sum_0 + _S17 * float4((_S14[i_0] * _S15[j_0])) ;

#line 78
            i_0 = i_0 + int(1);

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


#line 2839 "core.meta.slang"
uint2 gripTileSize_0(KernelContext_0 thread* kernelContext_3)
{

#line 57 "GripKernel.slang"
    return uint2(uint(kernelContext_3->tile_0->destinationBounds_0.z - kernelContext_3->tile_0->destinationBounds_0.x), uint(kernelContext_3->tile_0->destinationBounds_0.w - kernelContext_3->tile_0->destinationBounds_0.y));
}


#line 57
bool gripInsideTile_0(uint2 _S18, KernelContext_0 thread* kernelContext_4)
{

#line 57
    uint2 _S19 = gripTileSize_0(kernelContext_4);

#line 57
    bool _S20;

#line 65
    if((_S18.x) < (_S19.x))
    {

#line 65
        _S20 = (_S18.y) < (_S19.y);

#line 65
    }
    else
    {

#line 65
        _S20 = false;

#line 65
    }

#line 65
    return _S20;
}


#line 65
float2 gripImagePixel_0(uint2 _S21, KernelContext_0 thread* kernelContext_5)
{

#line 65
    float4 d_0 = kernelContext_5->tile_0->destinationBounds_0;

#line 73
    if(((kernelContext_5->tile_0->reserved_0) & 1U) != 0U)
    {
        return float2(d_0.x + float(_S21.x) + 0.5f, d_0.y + float(_S21.y) + 0.5f);
    }
    return float2(d_0.x + float(_S21.x) + 0.5f, d_0.w - float(_S21.y) - 0.5f);
}


#line 88 "GripResample.slang"
[[kernel]] void gripResample(uint3 tid_0 [[thread_position_in_grid]], GripTile_0 constant* tile_1 [[buffer(1)]], GripResampleUniforms_0 constant* uniforms_1 [[buffer(0)]], texture2d<float, access::sample> image_1 [[texture(0)]], sampler bilinear_1 [[sampler(0)]], texture2d<float, access::read_write> destination_1 [[texture(1)]])
{

#line 88
    thread KernelContext_0 kernelContext_6;

#line 88
    (&kernelContext_6)->tile_0 = tile_1;

#line 88
    (&kernelContext_6)->uniforms_0 = uniforms_1;

#line 88
    (&kernelContext_6)->image_0 = image_1;

#line 88
    (&kernelContext_6)->bilinear_0 = bilinear_1;

#line 88
    (&kernelContext_6)->destination_0 = destination_1;

    uint2 _S22 = tid_0.xy;

#line 90
    bool _S23 = gripInsideTile_0(_S22, &kernelContext_6);

#line 90
    if(!_S23)
    {
        return;
    }

#line 92
    float2 _S24 = gripImagePixel_0(_S22, &kernelContext_6);


    float step_0 = 1.0f / float((&kernelContext_6)->uniforms_0->grid_0);
    float4 _S25 = float4(0.0f) ;

#line 96
    int j_1 = int(0);

#line 96
    float4 sum_2 = _S25;
    for(;;)
    {

#line 97
        if(j_1 < ((&kernelContext_6)->uniforms_0->grid_0))
        {
        }
        else
        {

#line 97
            break;
        }

#line 97
        int i_1 = int(0);

#line 97
        float4 sum_3 = sum_2;

        for(;;)
        {

#line 99
            if(i_1 < ((&kernelContext_6)->uniforms_0->grid_0))
            {
            }
            else
            {

#line 99
                break;
            }

#line 99
            float2 _S26 = float2(0.5f) ;

            float3 p_0 = float3(_S24 + (float2(float(i_1), float(j_1)) + _S26) * float2(step_0)  - _S26, 1.0f);
            float w_0 = dot((&kernelContext_6)->uniforms_0->row2_0.xyz, p_0);
            if(w_0 > 0.0f)
            {

#line 103
                float4 _S27 = gripResampleAt_0(float2(dot((&kernelContext_6)->uniforms_0->row0_0.xyz, p_0), dot((&kernelContext_6)->uniforms_0->row1_0.xyz, p_0)) / float2(w_0) , &kernelContext_6);

#line 103
                sum_3 = sum_3 + _S27;

#line 103
            }

#line 99
            i_1 = i_1 + int(1);

#line 99
        }

#line 97
        j_1 = j_1 + int(1);

#line 97
        sum_2 = sum_3;

#line 97
    }

#line 109
    float4 sum_4 = sum_2 * float4((step_0 * step_0)) ;
    if(((&kernelContext_6)->uniforms_0->imageAlpha_0) != int(0))
    {

#line 110
        sum_2 = float4(sum_4.x) ;

#line 110
    }
    else
    {

#line 110
        sum_2 = sum_4;

#line 110
    }

#line 110
    (&kernelContext_6)->destination_0.write(sum_2,_S22);
    return;
}

