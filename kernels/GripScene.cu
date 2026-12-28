#include "slang-cuda-prelude.h"


#line 37 "GripScene.slang"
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


#line 30 "GripKernel.slang"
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


#line 55 "GripScene.slang"
struct GlobalParams_0
{
    GripSceneUniforms_0* uniforms_0;
    GripTile_0* tile_0;
    CUtexObject source_0;
    CUtexObject sprites_0;
    CUsurfObject destination_0;
    SamplerState bilinear_0;
};


#line 55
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


#line 10374
static __device__ float dot_0(float2  x_2, float2  y_2)
{

#line 10401
    return x_2.x * y_2.x + x_2.y * y_2.y;
}


#line 12709
static __device__ float4  lerp_0(float4  x_3, float4  y_3, float4  s_0)
{

#line 12721
    return x_3 + (y_3 - x_3) * s_0;
}


#line 9303
static __device__ int2  clamp_0(int2  x_4, int2  minBound_0, int2  maxBound_0)
{

#line 9321
    return min_0(max_0(x_4, minBound_0), maxBound_0);
}


#line 11426
static __device__ float2  floor_0(float2  x_5)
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
        *_slang_vector_get_element_ptr(&result_2, i_2) = (F32_floor((_slang_vector_get_element(x_5, i_2))));

#line 7569
        i_2 = i_2 + int(1);

#line 7569
    }

#line 7569
    return result_2;
}


#line 137 "GripScene.slang"
static __device__ GripTileMap_0 slang_ldg_0(GripTileMap_0 * ptr_0)
{

#line 137
    float4  _S1 = __ldg(&ptr_0->u_0);

#line 137
    float4  _S2 = __ldg(&ptr_0->v_0);

#line 137
    GripTileMap_0 _S3 = { _S1, _S2 };

#line 137
    return _S3;
}


#line 74
static __device__ float4  gripSourceTexel_0(int2  texel_0, int2  size_0)
{
    int3  _S4 = make_int3 (clamp_0(texel_0, make_int2 (int(0), int(0)), size_0 - make_int2 (int(1), int(1))).x, clamp_0(texel_0, make_int2 (int(0), int(0)), size_0 - make_int2 (int(1), int(1))).y, int(0));

#line 76
    float4  c_0 = (tex2Dfetch_int<float4 >((globalParams_0->source_0), ((_S4)).x, ((_S4)).y, ((_S4)).z));

#line 76
    int _S5 = __ldg(&globalParams_0->uniforms_0->flags_0);
    if((_S5 & int(4)) != int(0))
    {
        float _S6 = c_0.x;

#line 79
        return make_float4 (_S6, _S6, _S6, _S6);
    }

#line 79
    int _S7 = __ldg(&globalParams_0->uniforms_0->flags_0);

    if((_S7 & int(2)) != int(0))
    {
        float _S8 = c_0.w;

#line 83
        return make_float4 ((float3 {c_0.x, c_0.y, c_0.z} * make_float3 (_S8)).x, (float3 {c_0.x, c_0.y, c_0.z} * make_float3 (_S8)).y, (float3 {c_0.x, c_0.y, c_0.z} * make_float3 (_S8)).z, _S8);
    }
    return c_0;
}




static __device__ float2  gripTexCoord_0(uint _S9, float2  _S10)
{

#line 92 "GripKernel.slang"
    if(_S9 >= 16U)
    {
        return make_float2 (0.0f);
    }

#line 94
    GripTileMap_0 _S11 = slang_ldg_0(&globalParams_0->tile_0->textures_0[_S9]);

#line 94
    float4  _S12 = _S11.u_0;

#line 94
    float4  _S13 = _S11.v_0;


    return make_float2 (dot_0(float2 {_S12.x, _S12.y}, _S10) + _S11.u_0.z, dot_0(float2 {_S13.x, _S13.y}, _S10) + _S11.v_0.z);
}


#line 89 "GripScene.slang"
static __device__ float4  gripSampleSource_0(float2  point_0)
{
    uint width_0;
    uint height_0;
    {uint32_t w, h; asm("txq.width.b32 %0, [%2]; txq.height.b32 %1, [%2];" : "=r"(w), "=r"(h) : "l"((globalParams_0->source_0))); *((&width_0)) = w;*((&height_0)) = h;};
    int2  size_1 = make_int2 (int(width_0), int(height_0));

#line 94
    float2  _S14 = gripTexCoord_0(0U, point_0);
    float2  _S15 = make_float2 ((float)size_1.x, (float)size_1.y);

#line 95
    float2  position_0 = _S14 * _S15 - make_float2 (0.5f);
    float2  origin_0 = floor_0(position_0);
    float2  t_0 = position_0 - origin_0;
    int2  _S16 = make_int2 ((int)origin_0.x, (int)origin_0.y);

#line 103
    float4  _S17 = make_float4 (t_0.x);

#line 103
    return lerp_0(lerp_0(gripSourceTexel_0(_S16, size_1), gripSourceTexel_0(_S16 + make_int2 (int(1), int(0)), size_1), _S17), lerp_0(gripSourceTexel_0(_S16 + make_int2 (int(0), int(1)), size_1), gripSourceTexel_0(_S16 + make_int2 (int(1), int(1)), size_1), _S17), make_float4 (t_0.y));
}


static __device__ float gripShapeWeight_0(float shape_0, float halfSide_0, float2  at_0)
{
    if(shape_0 == 0.0f)
    {

#line 109
        bool _S18;

        if((F32_abs((at_0.x))) <= halfSide_0)
        {

#line 111
            _S18 = (F32_abs((at_0.y))) <= halfSide_0;

#line 111
        }
        else
        {

#line 111
            _S18 = false;

#line 111
        }

#line 111
        float _S19;

#line 111
        if(_S18)
        {

#line 111
            _S19 = 1.0f;

#line 111
        }
        else
        {

#line 111
            _S19 = 0.0f;

#line 111
        }

#line 111
        return _S19;
    }
    float reached_0 = dot_0(at_0, at_0);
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
static __device__ float4  gripOver_0(float4  top_0, float4  under_0)
{
    return top_0 + under_0 * make_float4 (1.0f - top_0.w);
}


#line 2840 "core.meta.slang"
static __device__ uint2  gripTileSize_0()
{

#line 2840
    float4  _S20 = __ldg(&globalParams_0->tile_0->destinationBounds_0);

#line 57 "GripKernel.slang"
    return make_uint2 (uint(_S20.z - _S20.x), uint(_S20.w - _S20.y));
}


#line 57
static __device__ bool gripInsideTile_0(uint2  _S21)
{

#line 57
    uint2  _S22 = gripTileSize_0();

#line 57
    bool _S23;

#line 65
    if((_S21.x) < (_S22.x))
    {

#line 65
        _S23 = (_S21.y) < (_S22.y);

#line 65
    }
    else
    {

#line 65
        _S23 = false;

#line 65
    }

#line 65
    return _S23;
}


#line 65
static __device__ float2  gripImagePixel_0(uint2  _S24)
{

#line 65
    float4  _S25 = __ldg(&globalParams_0->tile_0->destinationBounds_0);

#line 65
    uint _S26 = __ldg(&globalParams_0->tile_0->reserved_0);

#line 73
    if((_S26 & 1U) != 0U)
    {
        return make_float2 (_S25.x + float(_S24.x) + 0.5f, _S25.y + float(_S24.y) + 0.5f);
    }
    return make_float2 (_S25.x + float(_S24.x) + 0.5f, _S25.w - float(_S24.y) - 0.5f);
}


#line 129 "GripScene.slang"
extern "C" __global__ void gripSceneKernel()
{

#line 129
    uint3  _S27 = blockIdx * blockDim + threadIdx;

    uint2  _S28 = uint2 {_S27.x, _S27.y};

#line 131
    bool _S29 = gripInsideTile_0(_S28);

#line 131
    if(!_S29)
    {
        return;
    }

#line 133
    float2  _S30 = gripImagePixel_0(_S28);


    float2  _S31 = _S30 - make_float2 (0.5f);

#line 136
    float4  _S32 = __ldg(&globalParams_0->uniforms_0->frame_0);
    float _S33 = _S32.x;

#line 137
    float4  _S34 = __ldg(&globalParams_0->uniforms_0->frame_0);
    float nearPlane_0 = _S34.y;

#line 138
    float4  _S35 = __ldg(&globalParams_0->uniforms_0->frame_0);
    float farPlane_0 = _S35.z;

    float4  _S36 = make_float4 (0.0f);

#line 141
    int _S37 = __ldg(&globalParams_0->uniforms_0->flags_0);

#line 141
    bool layerApplied_0;

#line 141
    float layerDepth_0;

#line 141
    float4  layer_0;

    if((_S37 & int(1)) != int(0))
    {
        float _S38 = _S30.x;

#line 145
        float4  _S39 = __ldg(&globalParams_0->uniforms_0->extent_0);

#line 145
        float _S40 = _S38 - _S39.x;

#line 145
        float4  _S41 = __ldg(&globalParams_0->uniforms_0->extent_0);

#line 145
        float ndcX_0 = _S40 / _S41.z * 2.0f - 1.0f;
        float _S42 = _S30.y;

#line 146
        float4  _S43 = __ldg(&globalParams_0->uniforms_0->extent_0);

#line 146
        float _S44 = _S42 - _S43.y;

#line 146
        float4  _S45 = __ldg(&globalParams_0->uniforms_0->extent_0);

#line 146
        float ndcY_0 = _S44 / _S45.w * 2.0f - 1.0f;

#line 146
        float4  _S46 = __ldg(&globalParams_0->uniforms_0->rayPerX_0);
        float3  _S47 = float3 {_S46.x, _S46.y, _S46.z} * make_float3 (ndcX_0);

#line 147
        float4  _S48 = __ldg(&globalParams_0->uniforms_0->rayPerY_0);

#line 147
        float3  _S49 = _S47 + float3 {_S48.x, _S48.y, _S48.z} * make_float3 (ndcY_0);

#line 147
        float4  _S50 = __ldg(&globalParams_0->uniforms_0->rayBase_0);

#line 147
        float3  ray_0 = _S49 + float3 {_S50.x, _S50.y, _S50.z};
        float _S51 = ray_0.z;

#line 148
        if((F32_abs((_S51))) > 9.999999960041972e-13f)
        {

#line 148
            float4  _S52 = __ldg(&globalParams_0->uniforms_0->eye_0);

            float t_1 = - _S52.z / _S51;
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

#line 151
                float4  _S53 = __ldg(&globalParams_0->uniforms_0->eye_0);

                float3  hit_0 = float3 {_S53.x, _S53.y, _S53.z} + ray_0 * make_float3 (t_1);
                float _S54 = hit_0.x;

#line 154
                float4  _S55 = __ldg(&globalParams_0->uniforms_0->eye_0);

#line 154
                float u_1 = _S54 / _S55.w + 0.5f;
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
                    float4  _S56 = __ldg(&globalParams_0->uniforms_0->sourceExtent_0);


                    float4  _S57 = gripSampleSource_0(make_float2 (_S56.x + u_1 * _S56.z, _S56.y + v_1 * _S56.w));

#line 159
                    layerDepth_0 = t_1;

#line 159
                    layer_0 = _S57;

#line 156
                }
                else
                {

#line 156
                    layerDepth_0 = 3.00000000549775576e+38f;

#line 156
                    layer_0 = _S36;

#line 156
                }

#line 151
            }
            else
            {

#line 151
                layerDepth_0 = 3.00000000549775576e+38f;

#line 151
                layer_0 = _S36;

#line 151
            }

#line 148
        }
        else
        {

#line 148
            layerDepth_0 = 3.00000000549775576e+38f;

#line 148
            layer_0 = _S36;

#line 148
        }

#line 143
    }
    else
    {

#line 143
        layerDepth_0 = 3.00000000549775576e+38f;

#line 143
        layer_0 = _S36;

#line 143
    }

#line 168
    FixedArray<float2 , 4>  _S58 = { {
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

#line 168
    layerApplied_0 = false;

#line 168
    float4  accumulated_0 = _S36;

#line 168
    int i_3 = int(0);
    for(;;)
    {

#line 169
        int _S59 = __ldg(&globalParams_0->uniforms_0->spriteCount_0);

#line 169
        if(i_3 < _S59)
        {
        }
        else
        {

#line 169
            break;
        }
        int _S60 = int(3) * (i_3 / int(4096));

#line 171
        int _S61 = i_3 % int(4096);
        int3  _S62 = make_int3 (make_int2 (_S60, _S61).x, make_int2 (_S60, _S61).y, int(0));

#line 172
        float4  placement_0 = (tex2Dfetch_int<float4 >((globalParams_0->sprites_0), ((_S62)).x, ((_S62)).y, ((_S62)).z));
        int3  _S63 = make_int3 (_S60 + int(1), _S61, int(0));

#line 173
        float4  turn_0 = (tex2Dfetch_int<float4 >((globalParams_0->sprites_0), ((_S63)).x, ((_S63)).y, ((_S63)).z));
        float _S64 = placement_0.x;

#line 174
        float _S65 = turn_0.w;

#line 174
        bool _S66;

#line 174
        if((F32_abs((_S30.x - _S64))) > (_S65 / _S33 + 1.0f))
        {

#line 174
            _S66 = true;

#line 174
        }
        else
        {

#line 174
            _S66 = (F32_abs((_S30.y - placement_0.y))) > (_S65 + 1.0f);

#line 174
        }

#line 174
        if(_S66)
        {
            i_3 = i_3 + int(1);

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
            float dx_0 = (_S31.x + _S58[k_0].x - _S64) * _S33;
            float dy_0 = _S31.y + _S58[k_0].y - placement_0.y;
            float _S67 = turn_0.x;

#line 183
            float _S68 = turn_0.y;

            float coverage_1 = coverage_0 + gripShapeWeight_0(turn_0.z, placement_0.z, make_float2 (dx_0 * _S67 + dy_0 * _S68, dy_0 * _S67 - dx_0 * _S68));

#line 179
            k_0 = k_0 + int(1);

#line 179
            coverage_0 = coverage_1;

#line 179
        }

#line 187
        if(coverage_0 <= 0.0f)
        {
            i_3 = i_3 + int(1);

#line 169
            continue;
        }

#line 169
        bool _S69;

#line 191
        if(!layerApplied_0)
        {

#line 191
            _S69 = layerDepth_0 > (placement_0.w);

#line 191
        }
        else
        {

#line 191
            _S69 = false;

#line 191
        }

#line 191
        bool layerApplied_1;

#line 191
        float4  accumulated_1;

#line 191
        if(_S69)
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
        int3  _S70 = make_int3 (_S60 + int(2), _S61, int(0));
        float4  _S71 = gripOver_0((tex2Dfetch_int<float4 >((globalParams_0->sprites_0), ((_S70)).x, ((_S70)).y, ((_S70)).z)) * make_float4 (coverage_0 / 4.0f), accumulated_1);

#line 197
        layerApplied_0 = layerApplied_1;

#line 197
        accumulated_0 = _S71;

#line 169
        i_3 = i_3 + int(1);

#line 169
    }

#line 199
    if(!layerApplied_0)
    {

#line 199
        accumulated_0 = gripOver_0(layer_0, accumulated_0);

#line 199
    }

#line 199
    int _S72 = __ldg(&globalParams_0->uniforms_0->flags_0);



    if((_S72 & int(16)) != int(0))
    {

#line 203
        accumulated_0 = make_float4 (accumulated_0.w);

#line 203
    }
    else
    {

#line 203
        int _S73 = __ldg(&globalParams_0->uniforms_0->flags_0);



        if((_S73 & int(8)) != int(0))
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

#line 207
            float4  _S74 = accumulated_0;

            float _S75 = accumulated_0.w;

#line 209
            accumulated_0 = make_float4 ((float3 {_S74.x, _S74.y, _S74.z} / make_float3 (_S75)).x, (float3 {_S74.x, _S74.y, _S74.z} / make_float3 (_S75)).y, (float3 {_S74.x, _S74.y, _S74.z} / make_float3 (_S75)).z, _S75);

#line 207
        }

#line 203
    }

#line 211
    surf2Dwrite<float4 >((accumulated_0), (globalParams_0->destination_0), ((_S28)).x * 16, ((_S28)).y, SLANG_CUDA_BOUNDARY_MODE);
    return;
}

