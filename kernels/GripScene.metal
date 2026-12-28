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


#line 37 "GripScene.slang"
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


#line 74 "GripScene.slang"
float4 gripSourceTexel_0(int2 texel_0, int2 size_0, KernelContext_0 thread* kernelContext_0)
{
    int3 _S1 = int3(clamp(texel_0, int2(int(0), int(0)), size_0 - int2(int(1), int(1))), int(0));

#line 76
    float4 c_0 = ((kernelContext_0->source_0).read(vec<uint,2>(((_S1)).xy), uint(((_S1)).z)));
    if(((kernelContext_0->uniforms_0->flags_0) & int(4)) != int(0))
    {
        float _S2 = c_0.x;

#line 79
        return float4(_S2, _S2, _S2, _S2);
    }
    if(((kernelContext_0->uniforms_0->flags_0) & int(2)) != int(0))
    {
        float _S3 = c_0.w;

#line 83
        return float4(c_0.xyz * float3(_S3) , _S3);
    }
    return c_0;
}


#line 85
float2 gripTexCoord_0(uint _S4, float2 _S5, KernelContext_0 thread* kernelContext_1)
{

#line 92 "GripKernel.slang"
    if(_S4 >= 16U)
    {
        return float2(0.0f) ;
    }

    return float2(dot(kernelContext_1->tile_0->textures_0[_S4].u_0.xy, _S5) + kernelContext_1->tile_0->textures_0[_S4].u_0.z, dot(kernelContext_1->tile_0->textures_0[_S4].v_0.xy, _S5) + kernelContext_1->tile_0->textures_0[_S4].v_0.z);
}


#line 89 "GripScene.slang"
float4 gripSampleSource_0(float2 point_0, KernelContext_0 thread* kernelContext_2)
{

#line 89
    texture2d<float, access::sample> _S6 = kernelContext_2->source_0;

    thread uint width_0;
    thread uint height_0;
    (*((&width_0)) = (_S6).get_width(0)),(*((&height_0)) = (_S6).get_height(0));
    int2 size_1 = int2(int(width_0), int(height_0));

#line 94
    float2 _S7 = gripTexCoord_0(0U, point_0, kernelContext_2);
    float2 position_0 = _S7 * float2(size_1) - float2(0.5f) ;
    float2 origin_0 = floor(position_0);
    float2 t_0 = position_0 - origin_0;
    int2 _S8 = int2(origin_0);

#line 98
    float4 _S9 = gripSourceTexel_0(_S8, size_1, kernelContext_2);

#line 98
    float4 _S10 = gripSourceTexel_0(_S8 + int2(int(1), int(0)), size_1, kernelContext_2);

#line 98
    float4 _S11 = gripSourceTexel_0(_S8 + int2(int(0), int(1)), size_1, kernelContext_2);

#line 98
    float4 _S12 = gripSourceTexel_0(_S8 + int2(int(1), int(1)), size_1, kernelContext_2);

#line 103
    float4 _S13 = float4(t_0.x) ;

#line 103
    return mix(mix(_S9, _S10, _S13), mix(_S11, _S12, _S13), float4(t_0.y) );
}


float gripShapeWeight_0(float shape_0, float halfSide_0, float2 at_0)
{
    if(shape_0 == 0.0f)
    {

#line 109
        bool _S14;

        if((abs(at_0.x)) <= halfSide_0)
        {

#line 111
            _S14 = (abs(at_0.y)) <= halfSide_0;

#line 111
        }
        else
        {

#line 111
            _S14 = false;

#line 111
        }

#line 111
        float _S15;

#line 111
        if(_S14)
        {

#line 111
            _S15 = 1.0f;

#line 111
        }
        else
        {

#line 111
            _S15 = 0.0f;

#line 111
        }

#line 111
        return _S15;
    }
    float reached_0 = dot(at_0, at_0);
    float edge_0 = halfSide_0 * halfSide_0;
    if(!(reached_0 < edge_0))
    {
        return 0.0f;
    }
    if(shape_0 == 1.0f)
    {
        return 1.0f;
    }
    float left_0 = 1.0f - reached_0 / edge_0;
    return left_0 * left_0;
}


#line 68
float4 gripOver_0(float4 top_0, float4 under_0)
{
    return top_0 + under_0 * float4((1.0f - top_0.w)) ;
}


#line 2839 "core.meta.slang"
uint2 gripTileSize_0(KernelContext_0 thread* kernelContext_3)
{

#line 57 "GripKernel.slang"
    return uint2(uint(kernelContext_3->tile_0->destinationBounds_0.z - kernelContext_3->tile_0->destinationBounds_0.x), uint(kernelContext_3->tile_0->destinationBounds_0.w - kernelContext_3->tile_0->destinationBounds_0.y));
}


#line 57
bool gripInsideTile_0(uint2 _S16, KernelContext_0 thread* kernelContext_4)
{

#line 57
    uint2 _S17 = gripTileSize_0(kernelContext_4);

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
float2 gripImagePixel_0(uint2 _S19, KernelContext_0 thread* kernelContext_5)
{

#line 65
    float4 d_0 = kernelContext_5->tile_0->destinationBounds_0;

#line 73
    if(((kernelContext_5->tile_0->reserved_0) & 1U) != 0U)
    {
        return float2(d_0.x + float(_S19.x) + 0.5f, d_0.y + float(_S19.y) + 0.5f);
    }
    return float2(d_0.x + float(_S19.x) + 0.5f, d_0.w - float(_S19.y) - 0.5f);
}


#line 129 "GripScene.slang"
[[kernel]] void gripSceneKernel(uint3 tid_0 [[thread_position_in_grid]], GripTile_0 constant* tile_1 [[buffer(1)]], GripSceneUniforms_0 constant* uniforms_1 [[buffer(0)]], texture2d<float, access::sample> source_1 [[texture(0)]], texture2d<float, access::sample> sprites_1 [[texture(1)]], texture2d<float, access::read_write> destination_1 [[texture(2)]])
{

#line 129
    thread KernelContext_0 kernelContext_6;

#line 129
    (&kernelContext_6)->tile_0 = tile_1;

#line 129
    (&kernelContext_6)->uniforms_0 = uniforms_1;

#line 129
    (&kernelContext_6)->source_0 = source_1;

#line 129
    (&kernelContext_6)->sprites_0 = sprites_1;

#line 129
    (&kernelContext_6)->destination_0 = destination_1;

    uint2 _S20 = tid_0.xy;

#line 131
    bool _S21 = gripInsideTile_0(_S20, &kernelContext_6);

#line 131
    if(!_S21)
    {
        return;
    }

#line 133
    float2 _S22 = gripImagePixel_0(_S20, &kernelContext_6);


    float2 _S23 = _S22 - float2(0.5f) ;
    float _S24 = (&kernelContext_6)->uniforms_0->frame_0.x;
    float nearPlane_0 = (&kernelContext_6)->uniforms_0->frame_0.y;
    float farPlane_0 = (&kernelContext_6)->uniforms_0->frame_0.z;

    float4 _S25 = float4(0.0f) ;

#line 141
    bool layerApplied_0;

#line 141
    float layerDepth_0;

#line 141
    float4 layer_0;

    if((((&kernelContext_6)->uniforms_0->flags_0) & int(1)) != int(0))
    {


        float3 ray_0 = (&kernelContext_6)->uniforms_0->rayPerX_0.xyz * float3(((_S22.x - (&kernelContext_6)->uniforms_0->extent_0.x) / (&kernelContext_6)->uniforms_0->extent_0.z * 2.0f - 1.0f))  + (&kernelContext_6)->uniforms_0->rayPerY_0.xyz * float3(((_S22.y - (&kernelContext_6)->uniforms_0->extent_0.y) / (&kernelContext_6)->uniforms_0->extent_0.w * 2.0f - 1.0f))  + (&kernelContext_6)->uniforms_0->rayBase_0.xyz;
        float _S26 = ray_0.z;

#line 148
        if((abs(_S26)) > 9.999999960041972e-13f)
        {
            float t_1 = - (&kernelContext_6)->uniforms_0->eye_0.z / _S26;
            if(t_1 >= nearPlane_0)
            {

#line 151
                layerApplied_0 = t_1 <= farPlane_0;

#line 151
            }
            else
            {

#line 151
                layerApplied_0 = false;

#line 151
            }

#line 151
            if(layerApplied_0)
            {
                float3 hit_0 = (&kernelContext_6)->uniforms_0->eye_0.xyz + ray_0 * float3(t_1) ;
                float u_1 = hit_0.x / (&kernelContext_6)->uniforms_0->eye_0.w + 0.5f;
                float v_1 = hit_0.y + 0.5f;
                if(u_1 >= 0.0f)
                {

#line 156
                    layerApplied_0 = u_1 <= 1.0f;

#line 156
                }
                else
                {

#line 156
                    layerApplied_0 = false;

#line 156
                }

#line 156
                if(layerApplied_0)
                {

#line 156
                    layerApplied_0 = v_1 >= 0.0f;

#line 156
                }
                else
                {

#line 156
                    layerApplied_0 = false;

#line 156
                }

#line 156
                if(layerApplied_0)
                {

#line 156
                    layerApplied_0 = v_1 <= 1.0f;

#line 156
                }
                else
                {

#line 156
                    layerApplied_0 = false;

#line 156
                }

#line 156
                if(layerApplied_0)
                {

#line 156
                    float4 _S27 = gripSampleSource_0(float2((&kernelContext_6)->uniforms_0->sourceExtent_0.x + u_1 * (&kernelContext_6)->uniforms_0->sourceExtent_0.z, (&kernelContext_6)->uniforms_0->sourceExtent_0.y + v_1 * (&kernelContext_6)->uniforms_0->sourceExtent_0.w), &kernelContext_6);

#line 156
                    layerDepth_0 = t_1;

#line 156
                    layer_0 = _S27;

#line 156
                }
                else
                {

#line 156
                    layerDepth_0 = 3.00000000549775576e+38f;

#line 156
                    layer_0 = _S25;

#line 156
                }

#line 151
            }
            else
            {

#line 151
                layerDepth_0 = 3.00000000549775576e+38f;

#line 151
                layer_0 = _S25;

#line 151
            }

#line 148
        }
        else
        {

#line 148
            layerDepth_0 = 3.00000000549775576e+38f;

#line 148
            layer_0 = _S25;

#line 148
        }

#line 143
    }
    else
    {

#line 143
        layerDepth_0 = 3.00000000549775576e+38f;

#line 143
        layer_0 = _S25;

#line 143
    }

#line 168
    array<float2, int(4)> _S28 = { { float2(0.375f, 0.125f), float2(0.875f, 0.375f), float2(0.125f, 0.625f), float2(0.625f, 0.875f) } };

#line 168
    layerApplied_0 = false;

#line 168
    float4 accumulated_0 = _S25;

#line 168
    int i_0 = int(0);
    for(;;)
    {

#line 169
        if(i_0 < ((&kernelContext_6)->uniforms_0->spriteCount_0))
        {
        }
        else
        {

#line 169
            break;
        }
        int _S29 = int(3) * (i_0 / int(4096));

#line 171
        int _S30 = i_0 % int(4096);
        int3 _S31 = int3(int2(_S29, _S30), int(0));

#line 172
        float4 placement_0 = (((&kernelContext_6)->sprites_0).read(vec<uint,2>(((_S31)).xy), uint(((_S31)).z)));
        int3 _S32 = int3(_S29 + int(1), _S30, int(0));

#line 173
        float4 turn_0 = (((&kernelContext_6)->sprites_0).read(vec<uint,2>(((_S32)).xy), uint(((_S32)).z)));
        float _S33 = placement_0.x;

#line 174
        float _S34 = turn_0.w;

#line 174
        bool _S35;

#line 174
        if((abs(_S22.x - _S33)) > (_S34 / _S24 + 1.0f))
        {

#line 174
            _S35 = true;

#line 174
        }
        else
        {

#line 174
            _S35 = (abs(_S22.y - placement_0.y)) > (_S34 + 1.0f);

#line 174
        }

#line 174
        if(_S35)
        {
            i_0 = i_0 + int(1);

#line 169
            continue;
        }

#line 169
        int k_0 = int(0);

#line 169
        float coverage_0 = 0.0f;

#line 179
        for(;;)
        {

#line 179
            if(k_0 < int(4))
            {
            }
            else
            {

#line 179
                break;
            }
            float dx_0 = (_S23.x + _S28[k_0].x - _S33) * _S24;
            float dy_0 = _S23.y + _S28[k_0].y - placement_0.y;
            float _S36 = turn_0.x;

#line 183
            float _S37 = turn_0.y;

            float coverage_1 = coverage_0 + gripShapeWeight_0(turn_0.z, placement_0.z, float2(dx_0 * _S36 + dy_0 * _S37, dy_0 * _S36 - dx_0 * _S37));

#line 179
            k_0 = k_0 + int(1);

#line 179
            coverage_0 = coverage_1;

#line 179
        }

#line 187
        if(coverage_0 <= 0.0f)
        {
            i_0 = i_0 + int(1);

#line 169
            continue;
        }

#line 169
        bool _S38;

#line 191
        if(!layerApplied_0)
        {

#line 191
            _S38 = layerDepth_0 > (placement_0.w);

#line 191
        }
        else
        {

#line 191
            _S38 = false;

#line 191
        }

#line 191
        bool layerApplied_1;

#line 191
        float4 accumulated_1;

#line 191
        if(_S38)
        {

#line 191
            accumulated_1 = gripOver_0(layer_0, accumulated_0);

#line 191
            layerApplied_1 = true;

#line 191
        }
        else
        {

#line 191
            accumulated_1 = accumulated_0;

#line 191
            layerApplied_1 = layerApplied_0;

#line 191
        }

#line 196
        int3 _S39 = int3(_S29 + int(2), _S30, int(0));
        float4 _S40 = gripOver_0((((&kernelContext_6)->sprites_0).read(vec<uint,2>(((_S39)).xy), uint(((_S39)).z))) * float4((coverage_0 / 4.0f)) , accumulated_1);

#line 197
        layerApplied_0 = layerApplied_1;

#line 197
        accumulated_0 = _S40;

#line 169
        i_0 = i_0 + int(1);

#line 169
    }

#line 199
    if(!layerApplied_0)
    {

#line 199
        accumulated_0 = gripOver_0(layer_0, accumulated_0);

#line 199
    }



    if((((&kernelContext_6)->uniforms_0->flags_0) & int(16)) != int(0))
    {

#line 203
        accumulated_0 = float4(accumulated_0.w) ;

#line 203
    }
    else
    {

        if((((&kernelContext_6)->uniforms_0->flags_0) & int(8)) != int(0))
        {

#line 207
            layerApplied_0 = (accumulated_0.w) > 0.0f;

#line 207
        }
        else
        {

#line 207
            layerApplied_0 = false;

#line 207
        }

#line 207
        if(layerApplied_0)
        {
            float _S41 = accumulated_0.w;

#line 209
            accumulated_0 = float4(accumulated_0.xyz / float3(_S41) , _S41);

#line 207
        }

#line 203
    }

#line 211
    (&kernelContext_6)->destination_0.write(accumulated_0,_S20);
    return;
}

