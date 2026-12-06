#include <metal_stdlib>
#include <metal_math>
#include <metal_texture>
using namespace metal;

#line 29 "GripKernel.slang"
struct GripTileMap_0
{
    float4 u_0;
    float4 v_0;
};


#line 41
struct GripTile_0
{
    float4 destinationBounds_0;
    float2 pixelScale_0;
    uint textureCount_0;
    uint reserved_0;
    array<GripTileMap_0, int(16)> textures_0;
};


#line 36 "GripScene.slang"
struct GripSceneUniforms_0
{
    float4 extent_0;
    float4 frame_0;
    float4 eye_0;
    float4 rayPerX_0;
    float4 rayPerY_0;
    float4 rayBase_0;
    float4 sourceExtent_0;
    int spriteCount_0;
    int flags_0;
};


#line 5423 "hlsl.meta.slang"
struct KernelContext_0
{
    GripTile_0 constant* tile_0;
    GripSceneUniforms_0 constant* uniforms_0;
    texture2d<float, access::sample> source_0;
    texture2d<float, access::sample> sprites_0;
    texture2d<float, access::read_write> destination_0;
};


#line 69 "GripScene.slang"
float4 gripSourceTexel_0(int2 texel_0, int2 size_0, KernelContext_0 thread* kernelContext_0)
{
    int3 _S1 = int3(clamp(texel_0, int2(int(0), int(0)), size_0 - int2(int(1), int(1))), int(0));

#line 71
    float4 c_0 = ((kernelContext_0->source_0).read(vec<uint,2>(((_S1)).xy), uint(((_S1)).z)));
    if(((kernelContext_0->uniforms_0->flags_0) & int(4)) != int(0))
    {
        float _S2 = c_0.x;

#line 74
        return float4(_S2, _S2, _S2, _S2);
    }
    if(((kernelContext_0->uniforms_0->flags_0) & int(2)) != int(0))
    {
        float _S3 = c_0.w;

#line 78
        return float4(c_0.xyz * float3(_S3) , _S3);
    }
    return c_0;
}


#line 80
float2 gripTexCoord_0(uint _S4, float2 _S5, KernelContext_0 thread* kernelContext_1)
{

#line 81 "GripKernel.slang"
    if(_S4 >= 16U)
    {
        return float2(0.0f) ;
    }

    return float2(dot(kernelContext_1->tile_0->textures_0[_S4].u_0.xy, _S5) + kernelContext_1->tile_0->textures_0[_S4].u_0.z, dot(kernelContext_1->tile_0->textures_0[_S4].v_0.xy, _S5) + kernelContext_1->tile_0->textures_0[_S4].v_0.z);
}


#line 84 "GripScene.slang"
float4 gripSampleSource_0(float2 point_0, KernelContext_0 thread* kernelContext_2)
{

#line 84
    texture2d<float, access::sample> _S6 = kernelContext_2->source_0;

    thread uint width_0;
    thread uint height_0;
    (*((&width_0)) = (_S6).get_width(0)),(*((&height_0)) = (_S6).get_height(0));
    int2 size_1 = int2(int(width_0), int(height_0));

#line 89
    float2 _S7 = gripTexCoord_0(0U, point_0, kernelContext_2);
    float2 position_0 = _S7 * float2(size_1) - float2(0.5f) ;
    float2 origin_0 = floor(position_0);
    float2 t_0 = position_0 - origin_0;
    int2 _S8 = int2(origin_0);

#line 93
    float4 _S9 = gripSourceTexel_0(_S8, size_1, kernelContext_2);

#line 93
    float4 _S10 = gripSourceTexel_0(_S8 + int2(int(1), int(0)), size_1, kernelContext_2);

#line 93
    float4 _S11 = gripSourceTexel_0(_S8 + int2(int(0), int(1)), size_1, kernelContext_2);

#line 93
    float4 _S12 = gripSourceTexel_0(_S8 + int2(int(1), int(1)), size_1, kernelContext_2);

#line 98
    float4 _S13 = float4(t_0.x) ;

#line 98
    return mix(mix(_S9, _S10, _S13), mix(_S11, _S12, _S13), float4(t_0.y) );
}


#line 63
float4 gripOver_0(float4 top_0, float4 under_0)
{
    return top_0 + under_0 * float4((1.0f - top_0.w)) ;
}


#line 2839 "core.meta.slang"
uint2 gripTileSize_0(KernelContext_0 thread* kernelContext_3)
{

#line 54 "GripKernel.slang"
    return uint2(uint(kernelContext_3->tile_0->destinationBounds_0.z - kernelContext_3->tile_0->destinationBounds_0.x), uint(kernelContext_3->tile_0->destinationBounds_0.w - kernelContext_3->tile_0->destinationBounds_0.y));
}


#line 54
bool gripInsideTile_0(uint2 _S14, KernelContext_0 thread* kernelContext_4)
{

#line 54
    uint2 _S15 = gripTileSize_0(kernelContext_4);

#line 54
    bool _S16;

#line 62
    if((_S14.x) < (_S15.x))
    {

#line 62
        _S16 = (_S14.y) < (_S15.y);

#line 62
    }
    else
    {

#line 62
        _S16 = false;

#line 62
    }

#line 62
    return _S16;
}


#line 62
float2 gripImagePixel_0(uint2 _S17, KernelContext_0 thread* kernelContext_5)
{

#line 62
    float4 d_0 = kernelContext_5->tile_0->destinationBounds_0;

#line 70
    if(((kernelContext_5->tile_0->reserved_0) & 1U) != 0U)
    {
        return float2(d_0.x + float(_S17.x) + 0.5f, d_0.y + float(_S17.y) + 0.5f);
    }
    return float2(d_0.x + float(_S17.x) + 0.5f, d_0.w - float(_S17.y) - 0.5f);
}


#line 103 "GripScene.slang"
[[kernel]] void gripSceneKernel(uint3 tid_0 [[thread_position_in_grid]], GripTile_0 constant* tile_1 [[buffer(1)]], GripSceneUniforms_0 constant* uniforms_1 [[buffer(0)]], texture2d<float, access::sample> source_1 [[texture(0)]], texture2d<float, access::sample> sprites_1 [[texture(1)]], texture2d<float, access::read_write> destination_1 [[texture(2)]])
{

#line 103
    bool _S18;

#line 103
    thread KernelContext_0 kernelContext_6;

#line 103
    (&kernelContext_6)->tile_0 = tile_1;

#line 103
    (&kernelContext_6)->uniforms_0 = uniforms_1;

#line 103
    (&kernelContext_6)->source_0 = source_1;

#line 103
    (&kernelContext_6)->sprites_0 = sprites_1;

#line 103
    (&kernelContext_6)->destination_0 = destination_1;

    uint2 _S19 = tid_0.xy;

#line 105
    bool _S20 = gripInsideTile_0(_S19, &kernelContext_6);

#line 105
    if(!_S20)
    {
        return;
    }

#line 107
    float2 _S21 = gripImagePixel_0(_S19, &kernelContext_6);


    float2 _S22 = _S21 - float2(0.5f) ;
    float _S23 = (&kernelContext_6)->uniforms_0->frame_0.x;
    float nearPlane_0 = (&kernelContext_6)->uniforms_0->frame_0.y;
    float farPlane_0 = (&kernelContext_6)->uniforms_0->frame_0.z;

    float4 _S24 = float4(0.0f) ;

#line 115
    bool layerApplied_0;

#line 115
    float layerDepth_0;

#line 115
    float4 layer_0;

    if((((&kernelContext_6)->uniforms_0->flags_0) & int(1)) != int(0))
    {


        float3 ray_0 = (&kernelContext_6)->uniforms_0->rayPerX_0.xyz * float3(((_S21.x - (&kernelContext_6)->uniforms_0->extent_0.x) / (&kernelContext_6)->uniforms_0->extent_0.z * 2.0f - 1.0f))  + (&kernelContext_6)->uniforms_0->rayPerY_0.xyz * float3(((_S21.y - (&kernelContext_6)->uniforms_0->extent_0.y) / (&kernelContext_6)->uniforms_0->extent_0.w * 2.0f - 1.0f))  + (&kernelContext_6)->uniforms_0->rayBase_0.xyz;
        float _S25 = ray_0.z;

#line 122
        if((abs(_S25)) > 9.999999960041972e-13f)
        {
            float t_1 = - (&kernelContext_6)->uniforms_0->eye_0.z / _S25;
            if(t_1 >= nearPlane_0)
            {

#line 125
                layerApplied_0 = t_1 <= farPlane_0;

#line 125
            }
            else
            {

#line 125
                layerApplied_0 = false;

#line 125
            }

#line 125
            if(layerApplied_0)
            {
                float3 hit_0 = (&kernelContext_6)->uniforms_0->eye_0.xyz + ray_0 * float3(t_1) ;
                float u_1 = hit_0.x / (&kernelContext_6)->uniforms_0->eye_0.w + 0.5f;
                float v_1 = hit_0.y + 0.5f;
                if(u_1 >= 0.0f)
                {

#line 130
                    layerApplied_0 = u_1 <= 1.0f;

#line 130
                }
                else
                {

#line 130
                    layerApplied_0 = false;

#line 130
                }

#line 130
                if(layerApplied_0)
                {

#line 130
                    layerApplied_0 = v_1 >= 0.0f;

#line 130
                }
                else
                {

#line 130
                    layerApplied_0 = false;

#line 130
                }

#line 130
                if(layerApplied_0)
                {

#line 130
                    layerApplied_0 = v_1 <= 1.0f;

#line 130
                }
                else
                {

#line 130
                    layerApplied_0 = false;

#line 130
                }

#line 130
                if(layerApplied_0)
                {

#line 130
                    float4 _S26 = gripSampleSource_0(float2((&kernelContext_6)->uniforms_0->sourceExtent_0.x + u_1 * (&kernelContext_6)->uniforms_0->sourceExtent_0.z, (&kernelContext_6)->uniforms_0->sourceExtent_0.y + v_1 * (&kernelContext_6)->uniforms_0->sourceExtent_0.w), &kernelContext_6);

#line 130
                    layerDepth_0 = t_1;

#line 130
                    layer_0 = _S26;

#line 130
                }
                else
                {

#line 130
                    layerDepth_0 = 3.00000000549775576e+38f;

#line 130
                    layer_0 = _S24;

#line 130
                }

#line 125
            }
            else
            {

#line 125
                layerDepth_0 = 3.00000000549775576e+38f;

#line 125
                layer_0 = _S24;

#line 125
            }

#line 122
        }
        else
        {

#line 122
            layerDepth_0 = 3.00000000549775576e+38f;

#line 122
            layer_0 = _S24;

#line 122
        }

#line 117
    }
    else
    {

#line 117
        layerDepth_0 = 3.00000000549775576e+38f;

#line 117
        layer_0 = _S24;

#line 117
    }

#line 142
    array<float2, int(4)> _S27 = { { float2(0.375f, 0.125f), float2(0.875f, 0.375f), float2(0.125f, 0.625f), float2(0.625f, 0.875f) } };

#line 142
    layerApplied_0 = false;

#line 142
    float4 accumulated_0 = _S24;

#line 142
    int i_0 = int(0);
    for(;;)
    {

#line 143
        if(i_0 < ((&kernelContext_6)->uniforms_0->spriteCount_0))
        {
        }
        else
        {

#line 143
            break;
        }
        int _S28 = int(3) * (i_0 / int(4096));

#line 145
        int _S29 = i_0 % int(4096);
        int3 _S30 = int3(int2(_S28, _S29), int(0));

#line 146
        float4 placement_0 = (((&kernelContext_6)->sprites_0).read(vec<uint,2>(((_S30)).xy), uint(((_S30)).z)));
        int3 _S31 = int3(_S28 + int(1), _S29, int(0));

#line 147
        float4 turn_0 = (((&kernelContext_6)->sprites_0).read(vec<uint,2>(((_S31)).xy), uint(((_S31)).z)));
        float _S32 = placement_0.x;

#line 148
        bool _S33;

#line 148
        if((abs(_S21.x - _S32)) > (turn_0.z + 1.0f))
        {

#line 148
            _S33 = true;

#line 148
        }
        else
        {

#line 148
            _S33 = (abs(_S21.y - placement_0.y)) > (turn_0.w + 1.0f);

#line 148
        }

#line 148
        if(_S33)
        {
            i_0 = i_0 + int(1);

#line 143
            continue;
        }

#line 143
        int k_0 = int(0);

#line 143
        int inside_0 = int(0);

#line 153
        for(;;)
        {

#line 153
            if(k_0 < int(4))
            {
            }
            else
            {

#line 153
                break;
            }
            float dx_0 = (_S22.x + _S27[k_0].x - _S32) * _S23;
            float dy_0 = _S22.y + _S27[k_0].y - placement_0.y;
            float _S34 = turn_0.x;

#line 157
            float _S35 = turn_0.y;
            float ly_0 = dy_0 * _S34 - dx_0 * _S35;
            float _S36 = placement_0.z;

#line 159
            if((abs(dx_0 * _S34 + dy_0 * _S35)) <= _S36)
            {

#line 159
                _S18 = (abs(ly_0)) <= _S36;

#line 159
            }
            else
            {

#line 159
                _S18 = false;

#line 159
            }

#line 159
            if(_S18)
            {

#line 159
                inside_0 = inside_0 + int(1);

#line 159
            }

#line 153
            k_0 = k_0 + int(1);

#line 153
        }

#line 164
        if(inside_0 == int(0))
        {
            i_0 = i_0 + int(1);

#line 143
            continue;
        }

#line 168
        if(!layerApplied_0)
        {

#line 168
            _S18 = layerDepth_0 > (placement_0.w);

#line 168
        }
        else
        {

#line 168
            _S18 = false;

#line 168
        }

#line 168
        bool layerApplied_1;

#line 168
        float4 accumulated_1;

#line 168
        if(_S18)
        {

#line 168
            accumulated_1 = gripOver_0(layer_0, accumulated_0);

#line 168
            layerApplied_1 = true;

#line 168
        }
        else
        {

#line 168
            accumulated_1 = accumulated_0;

#line 168
            layerApplied_1 = layerApplied_0;

#line 168
        }

#line 173
        int3 _S37 = int3(_S28 + int(2), _S29, int(0));
        float4 _S38 = gripOver_0((((&kernelContext_6)->sprites_0).read(vec<uint,2>(((_S37)).xy), uint(((_S37)).z))) * float4((float(inside_0) / 4.0f)) , accumulated_1);

#line 174
        layerApplied_0 = layerApplied_1;

#line 174
        accumulated_0 = _S38;

#line 143
        i_0 = i_0 + int(1);

#line 143
    }

#line 176
    if(!layerApplied_0)
    {

#line 176
        accumulated_0 = gripOver_0(layer_0, accumulated_0);

#line 176
    }



    if((((&kernelContext_6)->uniforms_0->flags_0) & int(16)) != int(0))
    {

#line 180
        accumulated_0 = float4(accumulated_0.w) ;

#line 180
    }
    else
    {

        if((((&kernelContext_6)->uniforms_0->flags_0) & int(8)) != int(0))
        {

#line 184
            layerApplied_0 = (accumulated_0.w) > 0.0f;

#line 184
        }
        else
        {

#line 184
            layerApplied_0 = false;

#line 184
        }

#line 184
        if(layerApplied_0)
        {
            float _S39 = accumulated_0.w;

#line 186
            accumulated_0 = float4(accumulated_0.xyz / float3(_S39) , _S39);

#line 184
        }

#line 180
    }

#line 188
    (&kernelContext_6)->destination_0.write(accumulated_0,_S19);
    return;
}

