#include "slang-cuda-prelude.h"


#line 36 "GripScene.slang"
struct GripSceneUniforms_0
{
    float4  extent_0;
    float4  frame_0;
    float4  eye_0;
    float4  rayPerX_0;
    float4  rayPerY_0;
    float4  rayBase_0;
    float4  sourceExtent_0;
    int spriteCount_0;
    int flags_0;
};


#line 29 "GripKernel.slang"
struct GripTileMap_0
{
    float4  u_0;
    float4  v_0;
};


#line 41
struct GripTile_0
{
    float4  destinationBounds_0;
    float2  pixelScale_0;
    uint textureCount_0;
    uint reserved_0;
    FixedArray<GripTileMap_0, 16>  textures_0;
};


#line 54 "GripScene.slang"
struct GlobalParams_0
{
    GripSceneUniforms_0* uniforms_0;
    GripTile_0* tile_0;
    CUtexObject source_0;
    CUtexObject sprites_0;
    CUsurfObject destination_0;
    SamplerState bilinear_0;
};


#line 54
extern "C" __constant__ GlobalParams_0 SLANG_globalParams;
#define globalParams_0 (&SLANG_globalParams)

#line 13393 "hlsl.meta.slang"
static __device__ int2  min_0(int2  x_0, int2  y_0)
{

#line 7575
    int2  result_0;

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
        *_slang_vector_get_element_ptr(&result_0, i_0) = (I32_min((_slang_vector_get_element(x_0, i_0)), (_slang_vector_get_element(y_0, i_0))));

#line 7575
        i_0 = i_0 + int(1);

#line 7575
    }

#line 7575
    return result_0;
}


#line 13131
static __device__ int2  max_0(int2  x_1, int2  y_1)
{

#line 7575
    int2  result_1;

#line 7575
    int i_1 = int(0);

#line 7575
    for(;;)
    {

#line 7575
        if(i_1 < int(2))
        {
        }
        else
        {

#line 7575
            break;
        }

#line 7575
        *_slang_vector_get_element_ptr(&result_1, i_1) = (I32_max((_slang_vector_get_element(x_1, i_1)), (_slang_vector_get_element(y_1, i_1))));

#line 7575
        i_1 = i_1 + int(1);

#line 7575
    }

#line 7575
    return result_1;
}


#line 12709
static __device__ float4  lerp_0(float4  x_2, float4  y_2, float4  s_0)
{

#line 12721
    return x_2 + (y_2 - x_2) * s_0;
}


#line 9303
static __device__ int2  clamp_0(int2  x_3, int2  minBound_0, int2  maxBound_0)
{

#line 9321
    return min_0(max_0(x_3, minBound_0), maxBound_0);
}


#line 11426
static __device__ float2  floor_0(float2  x_4)
{

#line 7569
    float2  result_2;

#line 7569
    int i_2 = int(0);

#line 7569
    for(;;)
    {

#line 7569
        if(i_2 < int(2))
        {
        }
        else
        {

#line 7569
            break;
        }

#line 7569
        *_slang_vector_get_element_ptr(&result_2, i_2) = (F32_floor((_slang_vector_get_element(x_4, i_2))));

#line 7569
        i_2 = i_2 + int(1);

#line 7569
    }

#line 7569
    return result_2;
}


#line 10374
static __device__ float dot_0(float2  x_5, float2  y_3)
{

#line 10401
    return x_5.x * y_3.x + x_5.y * y_3.y;
}


#line 111 "GripScene.slang"
static __device__ GripTileMap_0 slang_ldg_0(GripTileMap_0 * ptr_0)
{

#line 111
    float4  _S1 = __ldg(&ptr_0->u_0);

#line 111
    float4  _S2 = __ldg(&ptr_0->v_0);

#line 111
    GripTileMap_0 _S3 = { _S1, _S2 };

#line 111
    return _S3;
}


#line 69
static __device__ float4  gripSourceTexel_0(int2  texel_0, int2  size_0)
{
    int3  _S4 = make_int3 (clamp_0(texel_0, make_int2 (int(0), int(0)), size_0 - make_int2 (int(1), int(1))).x, clamp_0(texel_0, make_int2 (int(0), int(0)), size_0 - make_int2 (int(1), int(1))).y, int(0));

#line 71
    float4  c_0 = (tex2Dfetch_int<float4 >((globalParams_0->source_0), ((_S4)).x, ((_S4)).y, ((_S4)).z));

#line 71
    int _S5 = __ldg(&globalParams_0->uniforms_0->flags_0);
    if((_S5 & int(4)) != int(0))
    {
        float _S6 = c_0.x;

#line 74
        return make_float4 (_S6, _S6, _S6, _S6);
    }

#line 74
    int _S7 = __ldg(&globalParams_0->uniforms_0->flags_0);

    if((_S7 & int(2)) != int(0))
    {
        float _S8 = c_0.w;

#line 78
        return make_float4 ((float3 {c_0.x, c_0.y, c_0.z} * make_float3 (_S8)).x, (float3 {c_0.x, c_0.y, c_0.z} * make_float3 (_S8)).y, (float3 {c_0.x, c_0.y, c_0.z} * make_float3 (_S8)).z, _S8);
    }
    return c_0;
}




static __device__ float2  gripTexCoord_0(uint _S9, float2  _S10)
{

#line 81 "GripKernel.slang"
    if(_S9 >= 16U)
    {
        return make_float2 (0.0f);
    }

#line 83
    GripTileMap_0 _S11 = slang_ldg_0(&globalParams_0->tile_0->textures_0[_S9]);

#line 83
    float4  _S12 = _S11.u_0;

#line 83
    float4  _S13 = _S11.v_0;


    return make_float2 (dot_0(float2 {_S12.x, _S12.y}, _S10) + _S11.u_0.z, dot_0(float2 {_S13.x, _S13.y}, _S10) + _S11.v_0.z);
}


#line 84 "GripScene.slang"
static __device__ float4  gripSampleSource_0(float2  point_0)
{
    uint width_0;
    uint height_0;
    {uint32_t w, h; asm("txq.width.b32 %0, [%2]; txq.height.b32 %1, [%2];" : "=r"(w), "=r"(h) : "l"((globalParams_0->source_0))); *((&width_0)) = w;*((&height_0)) = h;};
    int2  size_1 = make_int2 (int(width_0), int(height_0));

#line 89
    float2  _S14 = gripTexCoord_0(0U, point_0);
    float2  _S15 = make_float2 ((float)size_1.x, (float)size_1.y);

#line 90
    float2  position_0 = _S14 * _S15 - make_float2 (0.5f);
    float2  origin_0 = floor_0(position_0);
    float2  t_0 = position_0 - origin_0;
    int2  _S16 = make_int2 ((int)origin_0.x, (int)origin_0.y);

#line 98
    float4  _S17 = make_float4 (t_0.x);

#line 98
    return lerp_0(lerp_0(gripSourceTexel_0(_S16, size_1), gripSourceTexel_0(_S16 + make_int2 (int(1), int(0)), size_1), _S17), lerp_0(gripSourceTexel_0(_S16 + make_int2 (int(0), int(1)), size_1), gripSourceTexel_0(_S16 + make_int2 (int(1), int(1)), size_1), _S17), make_float4 (t_0.y));
}


#line 63
static __device__ float4  gripOver_0(float4  top_0, float4  under_0)
{
    return top_0 + under_0 * make_float4 (1.0f - top_0.w);
}


#line 2840 "core.meta.slang"
static __device__ uint2  gripTileSize_0()
{

#line 2840
    float4  _S18 = __ldg(&globalParams_0->tile_0->destinationBounds_0);

#line 54 "GripKernel.slang"
    return make_uint2 (uint(_S18.z - _S18.x), uint(_S18.w - _S18.y));
}


#line 54
static __device__ bool gripInsideTile_0(uint2  _S19)
{

#line 54
    uint2  _S20 = gripTileSize_0();

#line 54
    bool _S21;

#line 62
    if((_S19.x) < (_S20.x))
    {

#line 62
        _S21 = (_S19.y) < (_S20.y);

#line 62
    }
    else
    {

#line 62
        _S21 = false;

#line 62
    }

#line 62
    return _S21;
}


#line 62
static __device__ float2  gripImagePixel_0(uint2  _S22)
{

#line 62
    float4  _S23 = __ldg(&globalParams_0->tile_0->destinationBounds_0);

#line 62
    uint _S24 = __ldg(&globalParams_0->tile_0->reserved_0);

#line 70
    if((_S24 & 1U) != 0U)
    {
        return make_float2 (_S23.x + float(_S22.x) + 0.5f, _S23.y + float(_S22.y) + 0.5f);
    }
    return make_float2 (_S23.x + float(_S22.x) + 0.5f, _S23.w - float(_S22.y) - 0.5f);
}


#line 103 "GripScene.slang"
extern "C" __global__ void gripSceneKernel()
{

#line 103
    bool _S25;

#line 103
    uint3  _S26 = blockIdx * blockDim + threadIdx;

    uint2  _S27 = uint2 {_S26.x, _S26.y};

#line 105
    bool _S28 = gripInsideTile_0(_S27);

#line 105
    if(!_S28)
    {
        return;
    }

#line 107
    float2  _S29 = gripImagePixel_0(_S27);


    float2  _S30 = _S29 - make_float2 (0.5f);

#line 110
    float4  _S31 = __ldg(&globalParams_0->uniforms_0->frame_0);
    float _S32 = _S31.x;

#line 111
    float4  _S33 = __ldg(&globalParams_0->uniforms_0->frame_0);
    float nearPlane_0 = _S33.y;

#line 112
    float4  _S34 = __ldg(&globalParams_0->uniforms_0->frame_0);
    float farPlane_0 = _S34.z;

    float4  _S35 = make_float4 (0.0f);

#line 115
    int _S36 = __ldg(&globalParams_0->uniforms_0->flags_0);

#line 115
    bool layerApplied_0;

#line 115
    float layerDepth_0;

#line 115
    float4  layer_0;

    if((_S36 & int(1)) != int(0))
    {
        float _S37 = _S29.x;

#line 119
        float4  _S38 = __ldg(&globalParams_0->uniforms_0->extent_0);

#line 119
        float _S39 = _S37 - _S38.x;

#line 119
        float4  _S40 = __ldg(&globalParams_0->uniforms_0->extent_0);

#line 119
        float ndcX_0 = _S39 / _S40.z * 2.0f - 1.0f;
        float _S41 = _S29.y;

#line 120
        float4  _S42 = __ldg(&globalParams_0->uniforms_0->extent_0);

#line 120
        float _S43 = _S41 - _S42.y;

#line 120
        float4  _S44 = __ldg(&globalParams_0->uniforms_0->extent_0);

#line 120
        float ndcY_0 = _S43 / _S44.w * 2.0f - 1.0f;

#line 120
        float4  _S45 = __ldg(&globalParams_0->uniforms_0->rayPerX_0);
        float3  _S46 = float3 {_S45.x, _S45.y, _S45.z} * make_float3 (ndcX_0);

#line 121
        float4  _S47 = __ldg(&globalParams_0->uniforms_0->rayPerY_0);

#line 121
        float3  _S48 = _S46 + float3 {_S47.x, _S47.y, _S47.z} * make_float3 (ndcY_0);

#line 121
        float4  _S49 = __ldg(&globalParams_0->uniforms_0->rayBase_0);

#line 121
        float3  ray_0 = _S48 + float3 {_S49.x, _S49.y, _S49.z};
        float _S50 = ray_0.z;

#line 122
        if((F32_abs((_S50))) > 9.999999960041972e-13f)
        {

#line 122
            float4  _S51 = __ldg(&globalParams_0->uniforms_0->eye_0);

            float t_1 = - _S51.z / _S50;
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

#line 125
                float4  _S52 = __ldg(&globalParams_0->uniforms_0->eye_0);

                float3  hit_0 = float3 {_S52.x, _S52.y, _S52.z} + ray_0 * make_float3 (t_1);
                float _S53 = hit_0.x;

#line 128
                float4  _S54 = __ldg(&globalParams_0->uniforms_0->eye_0);

#line 128
                float u_1 = _S53 / _S54.w + 0.5f;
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
                    float4  _S55 = __ldg(&globalParams_0->uniforms_0->sourceExtent_0);


                    float4  _S56 = gripSampleSource_0(make_float2 (_S55.x + u_1 * _S55.z, _S55.y + v_1 * _S55.w));

#line 133
                    layerDepth_0 = t_1;

#line 133
                    layer_0 = _S56;

#line 130
                }
                else
                {

#line 130
                    layerDepth_0 = 3.00000000549775576e+38f;

#line 130
                    layer_0 = _S35;

#line 130
                }

#line 125
            }
            else
            {

#line 125
                layerDepth_0 = 3.00000000549775576e+38f;

#line 125
                layer_0 = _S35;

#line 125
            }

#line 122
        }
        else
        {

#line 122
            layerDepth_0 = 3.00000000549775576e+38f;

#line 122
            layer_0 = _S35;

#line 122
        }

#line 117
    }
    else
    {

#line 117
        layerDepth_0 = 3.00000000549775576e+38f;

#line 117
        layer_0 = _S35;

#line 117
    }

#line 142
    FixedArray<float2 , 4>  _S57 = { {
        float2 {
            0.375f, 0.125f
        }, float2 {
            0.875f, 0.375f
        }, float2 {
            0.125f, 0.625f
        }, float2 {
            0.625f, 0.875f
        }
    } };

#line 142
    layerApplied_0 = false;

#line 142
    float4  accumulated_0 = _S35;

#line 142
    int i_3 = int(0);
    for(;;)
    {

#line 143
        int _S58 = __ldg(&globalParams_0->uniforms_0->spriteCount_0);

#line 143
        if(i_3 < _S58)
        {
        }
        else
        {

#line 143
            break;
        }
        int _S59 = int(3) * (i_3 / int(4096));

#line 145
        int _S60 = i_3 % int(4096);
        int3  _S61 = make_int3 (make_int2 (_S59, _S60).x, make_int2 (_S59, _S60).y, int(0));

#line 146
        float4  placement_0 = (tex2Dfetch_int<float4 >((globalParams_0->sprites_0), ((_S61)).x, ((_S61)).y, ((_S61)).z));
        int3  _S62 = make_int3 (_S59 + int(1), _S60, int(0));

#line 147
        float4  turn_0 = (tex2Dfetch_int<float4 >((globalParams_0->sprites_0), ((_S62)).x, ((_S62)).y, ((_S62)).z));
        float _S63 = placement_0.x;

#line 148
        bool _S64;

#line 148
        if((F32_abs((_S29.x - _S63))) > (turn_0.z + 1.0f))
        {

#line 148
            _S64 = true;

#line 148
        }
        else
        {

#line 148
            _S64 = (F32_abs((_S29.y - placement_0.y))) > (turn_0.w + 1.0f);

#line 148
        }

#line 148
        if(_S64)
        {
            i_3 = i_3 + int(1);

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
            float dx_0 = (_S30.x + _S57[k_0].x - _S63) * _S32;
            float dy_0 = _S30.y + _S57[k_0].y - placement_0.y;
            float _S65 = turn_0.x;

#line 157
            float _S66 = turn_0.y;
            float ly_0 = dy_0 * _S65 - dx_0 * _S66;
            float _S67 = placement_0.z;

#line 159
            if((F32_abs((dx_0 * _S65 + dy_0 * _S66))) <= _S67)
            {

#line 159
                _S25 = (F32_abs((ly_0))) <= _S67;

#line 159
            }
            else
            {

#line 159
                _S25 = false;

#line 159
            }

#line 159
            if(_S25)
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
            i_3 = i_3 + int(1);

#line 143
            continue;
        }

#line 168
        if(!layerApplied_0)
        {

#line 168
            _S25 = layerDepth_0 > (placement_0.w);

#line 168
        }
        else
        {

#line 168
            _S25 = false;

#line 168
        }

#line 168
        bool layerApplied_1;

#line 168
        float4  accumulated_1;

#line 168
        if(_S25)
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
        int3  _S68 = make_int3 (_S59 + int(2), _S60, int(0));
        float4  _S69 = gripOver_0((tex2Dfetch_int<float4 >((globalParams_0->sprites_0), ((_S68)).x, ((_S68)).y, ((_S68)).z)) * make_float4 (float(inside_0) / 4.0f), accumulated_1);

#line 174
        layerApplied_0 = layerApplied_1;

#line 174
        accumulated_0 = _S69;

#line 143
        i_3 = i_3 + int(1);

#line 143
    }

#line 176
    if(!layerApplied_0)
    {

#line 176
        accumulated_0 = gripOver_0(layer_0, accumulated_0);

#line 176
    }

#line 176
    int _S70 = __ldg(&globalParams_0->uniforms_0->flags_0);



    if((_S70 & int(16)) != int(0))
    {

#line 180
        accumulated_0 = make_float4 (accumulated_0.w);

#line 180
    }
    else
    {

#line 180
        int _S71 = __ldg(&globalParams_0->uniforms_0->flags_0);



        if((_S71 & int(8)) != int(0))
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

#line 184
            float4  _S72 = accumulated_0;

            float _S73 = accumulated_0.w;

#line 186
            accumulated_0 = make_float4 ((float3 {_S72.x, _S72.y, _S72.z} / make_float3 (_S73)).x, (float3 {_S72.x, _S72.y, _S72.z} / make_float3 (_S73)).y, (float3 {_S72.x, _S72.y, _S72.z} / make_float3 (_S73)).z, _S73);

#line 184
        }

#line 180
    }

#line 188
    surf2Dwrite<float4 >((accumulated_0), (globalParams_0->destination_0), ((_S27)).x * 16, ((_S27)).y, SLANG_CUDA_BOUNDARY_MODE);
    return;
}

