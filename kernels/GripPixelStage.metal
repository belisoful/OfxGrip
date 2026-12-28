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


#line 25 "GripPixelStage.slang"
struct GripStageUniforms_0
{
    float4 channels_0;
    float mix_0;
    int operation_0;
    int masked_0;
    int invertMask_0;
    int imageAlpha_0;
    int originalAlpha_0;
    int maskAlpha_0;
};


#line 5423 "hlsl.meta.slang"
struct KernelContext_0
{
    GripTile_0 constant* tile_0;
    GripStageUniforms_0 constant* uniforms_0;
    sampler bilinear_0;
    texture2d<float, access::sample> image_0;
    texture2d<float, access::sample> original_0;
    texture2d<float, access::sample> mask_0;
    texture2d<float, access::read_write> destination_0;
};


#line 46 "GripPixelStage.slang"
float4 gripStageTexel_0(texture2d<float, access::sample> texture_0, float2 uv_0, int alphaOnly_0, KernelContext_0 thread* kernelContext_0)
{
    float _S1 = uv_0.x;

#line 48
    bool _S2;

#line 48
    if(_S1 < 0.0f)
    {

#line 48
        _S2 = true;

#line 48
    }
    else
    {

#line 48
        _S2 = (uv_0.y) < 0.0f;

#line 48
    }

#line 48
    if(_S2)
    {

#line 48
        _S2 = true;

#line 48
    }
    else
    {

#line 48
        _S2 = _S1 > 1.0f;

#line 48
    }

#line 48
    if(_S2)
    {

#line 48
        _S2 = true;

#line 48
    }
    else
    {

#line 48
        _S2 = (uv_0.y) > 1.0f;

#line 48
    }

#line 48
    if(_S2)
    {
        return float4(0.0f) ;
    }
    float4 texel_0 = ((texture_0).sample((kernelContext_0->bilinear_0), (uv_0), level((0.0f))));

#line 52
    float4 _S3;
    if(alphaOnly_0 != int(0))
    {

#line 53
        _S3 = float4(0.0f, 0.0f, 0.0f, texel_0.x);

#line 53
    }
    else
    {

#line 53
        _S3 = texel_0;

#line 53
    }

#line 53
    return _S3;
}


#line 2839 "core.meta.slang"
uint2 gripTileSize_0(KernelContext_0 thread* kernelContext_1)
{

#line 57 "GripKernel.slang"
    return uint2(uint(kernelContext_1->tile_0->destinationBounds_0.z - kernelContext_1->tile_0->destinationBounds_0.x), uint(kernelContext_1->tile_0->destinationBounds_0.w - kernelContext_1->tile_0->destinationBounds_0.y));
}


#line 57
bool gripInsideTile_0(uint2 _S4, KernelContext_0 thread* kernelContext_2)
{

#line 57
    uint2 _S5 = gripTileSize_0(kernelContext_2);

#line 57
    bool _S6;

#line 65
    if((_S4.x) < (_S5.x))
    {

#line 65
        _S6 = (_S4.y) < (_S5.y);

#line 65
    }
    else
    {

#line 65
        _S6 = false;

#line 65
    }

#line 65
    return _S6;
}


#line 65
float2 gripImagePixel_0(uint2 _S7, KernelContext_0 thread* kernelContext_3)
{

#line 65
    float4 d_0 = kernelContext_3->tile_0->destinationBounds_0;

#line 73
    if(((kernelContext_3->tile_0->reserved_0) & 1U) != 0U)
    {
        return float2(d_0.x + float(_S7.x) + 0.5f, d_0.y + float(_S7.y) + 0.5f);
    }
    return float2(d_0.x + float(_S7.x) + 0.5f, d_0.w - float(_S7.y) - 0.5f);
}


#line 77
float2 gripTexCoord_0(uint _S8, float2 _S9, KernelContext_0 thread* kernelContext_4)
{

#line 92
    if(_S8 >= 16U)
    {
        return float2(0.0f) ;
    }

    return float2(dot(kernelContext_4->tile_0->textures_0[_S8].u_0.xy, _S9) + kernelContext_4->tile_0->textures_0[_S8].u_0.z, dot(kernelContext_4->tile_0->textures_0[_S8].v_0.xy, _S9) + kernelContext_4->tile_0->textures_0[_S8].v_0.z);
}


#line 58 "GripPixelStage.slang"
[[kernel]] void gripPixelStage(uint3 tid_0 [[thread_position_in_grid]], GripTile_0 constant* tile_1 [[buffer(1)]], GripStageUniforms_0 constant* uniforms_1 [[buffer(0)]], sampler bilinear_1 [[sampler(0)]], texture2d<float, access::sample> image_1 [[texture(0)]], texture2d<float, access::sample> original_1 [[texture(1)]], texture2d<float, access::sample> mask_1 [[texture(2)]], texture2d<float, access::read_write> destination_1 [[texture(3)]])
{

#line 58
    thread KernelContext_0 kernelContext_5;

#line 58
    (&kernelContext_5)->tile_0 = tile_1;

#line 58
    (&kernelContext_5)->uniforms_0 = uniforms_1;

#line 58
    (&kernelContext_5)->bilinear_0 = bilinear_1;

#line 58
    (&kernelContext_5)->image_0 = image_1;

#line 58
    (&kernelContext_5)->original_0 = original_1;

#line 58
    (&kernelContext_5)->mask_0 = mask_1;

#line 58
    (&kernelContext_5)->destination_0 = destination_1;

    uint2 _S10 = tid_0.xy;

#line 60
    bool _S11 = gripInsideTile_0(_S10, &kernelContext_5);

#line 60
    if(!_S11)
    {
        return;
    }

#line 62
    float2 _S12 = gripImagePixel_0(_S10, &kernelContext_5);

#line 62
    float2 _S13 = gripTexCoord_0(0U, _S12, &kernelContext_5);

#line 62
    float4 _S14 = gripStageTexel_0((&kernelContext_5)->image_0, _S13, (&kernelContext_5)->uniforms_0->imageAlpha_0, &kernelContext_5);


    thread float4 color_0 = _S14;
    if(((&kernelContext_5)->uniforms_0->operation_0) == int(1))
    {
        color_0.xyz = color_0.xyz * float3(color_0.w) ;

#line 66
    }
    else
    {

        if(((&kernelContext_5)->uniforms_0->operation_0) == int(2))
        {

#line 70
            float3 _S15;

            if((color_0.w) > 0.0f)
            {

#line 72
                _S15 = color_0.xyz / float3(color_0.w) ;

#line 72
            }
            else
            {

#line 72
                _S15 = color_0.xyz;

#line 72
            }

#line 72
            color_0.xyz = _S15;

#line 70
        }
        else
        {

            if(((&kernelContext_5)->uniforms_0->operation_0) >= int(3))
            {

#line 74
                float2 _S16 = gripTexCoord_0(1U, _S12, &kernelContext_5);

#line 74
                float4 _S17 = gripStageTexel_0((&kernelContext_5)->original_0, _S16, (&kernelContext_5)->uniforms_0->originalAlpha_0, &kernelContext_5);


                float amount_0 = (&kernelContext_5)->uniforms_0->mix_0;

#line 77
                float amount_1;
                if(((&kernelContext_5)->uniforms_0->masked_0) != int(0))
                {

#line 78
                    float2 _S18 = gripTexCoord_0(2U, _S12, &kernelContext_5);

#line 78
                    float4 _S19 = gripStageTexel_0((&kernelContext_5)->mask_0, _S18, (&kernelContext_5)->uniforms_0->maskAlpha_0, &kernelContext_5);

                    float cover_0 = clamp(_S19.w, 0.0f, 1.0f);
                    if(((&kernelContext_5)->uniforms_0->invertMask_0) != int(0))
                    {

#line 81
                        amount_1 = 1.0f - cover_0;

#line 81
                    }
                    else
                    {

#line 81
                        amount_1 = cover_0;

#line 81
                    }

#line 81
                    amount_1 = amount_0 * amount_1;

#line 78
                }
                else
                {

#line 78
                    amount_1 = amount_0;

#line 78
                }

#line 83
                if(((&kernelContext_5)->uniforms_0->operation_0) == int(3))
                {

                    float4 weight_0 = float4(amount_1)  * (&kernelContext_5)->uniforms_0->channels_0;

                    color_0 = select(select(_S17 + (color_0 - _S17) * weight_0, color_0, weight_0 == (float4(1.0f) )), _S17, weight_0 == (float4(0.0f) ));

#line 83
                }
                else
                {

#line 92
                    color_0 = color_0 * float4(amount_1)  + _S17 * float4((1.0f - color_0.w * amount_1)) ;

#line 83
                }

#line 74
            }

#line 70
        }

#line 66
    }

#line 66
    int alphaOnly_1;

#line 96
    if(((&kernelContext_5)->uniforms_0->operation_0) == int(4))
    {

#line 96
        alphaOnly_1 = (&kernelContext_5)->uniforms_0->originalAlpha_0;

#line 96
    }
    else
    {

#line 96
        alphaOnly_1 = (&kernelContext_5)->uniforms_0->imageAlpha_0;

#line 96
    }

#line 96
    float4 _S20;
    if(alphaOnly_1 != int(0))
    {

#line 97
        _S20 = float4(color_0.w) ;

#line 97
    }
    else
    {

#line 97
        _S20 = color_0;

#line 97
    }

#line 97
    (&kernelContext_5)->destination_0.write(_S20,_S10);
    return;
}

