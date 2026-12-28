#include "slang-cpp-prelude.h"

#ifdef SLANG_PRELUDE_NAMESPACE
using namespace SLANG_PRELUDE_NAMESPACE;
#endif


#line 37 "GripScene.slang"
struct GripSceneUniforms_0
{
    Vector<float, 4>  extent_0;
    Vector<float, 4>  frame_0;
    Vector<float, 4>  eye_0;
    Vector<float, 4>  rayPerX_0;
    Vector<float, 4>  rayPerY_0;
    Vector<float, 4>  rayBase_0;
    Vector<float, 4>  sourceExtent_0;
    int32_t spriteCount_0;
    int32_t flags_0;
};


#line 30 "GripKernel.slang"
struct GripTileMap_0
{
    Vector<float, 4>  u_0;
    Vector<float, 4>  v_0;
};


#line 43
struct GripTile_0
{
    Vector<float, 4>  destinationBounds_0;
    Vector<float, 2>  pixelScale_0;
    uint32_t textureCount_0;
    uint32_t reserved_0;
    FixedArray<GripTileMap_0, 16>  textures_0;
    Vector<float, 4>  imageBounds_0;
};


#line 55 "GripScene.slang"
struct GlobalParams_0
{
    GripSceneUniforms_0* uniforms_0;
    GripTile_0* tile_0;
    Texture2D<Vector<float, 4> > source_0;
    Texture2D<Vector<float, 4> > sprites_0;
    RWTexture2D<Vector<float, 4> > destination_0;
    SamplerState bilinear_0;
};


#line 55
struct KernelContext_0
{
    GlobalParams_0* globalParams_0;
};


#line 13393 "hlsl.meta.slang"
static Vector<int32_t, 2>  min_0(Vector<int32_t, 2>  x_0, Vector<int32_t, 2>  y_0)
{

#line 7575
    Vector<int32_t, 2>  result_0;

#line 7575
    int32_t i_0 = int(0);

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
        result_0[i_0] = (I32_min((_slang_vector_get_element(x_0, i_0)), (_slang_vector_get_element(y_0, i_0))));

#line 7575
        i_0 = i_0 + int(1);

#line 7575
    }

#line 7575
    return result_0;
}


#line 13131
static Vector<int32_t, 2>  max_0(Vector<int32_t, 2>  x_1, Vector<int32_t, 2>  y_1)
{

#line 7575
    Vector<int32_t, 2>  result_1;

#line 7575
    int32_t i_1 = int(0);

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
        result_1[i_1] = (I32_max((_slang_vector_get_element(x_1, i_1)), (_slang_vector_get_element(y_1, i_1))));

#line 7575
        i_1 = i_1 + int(1);

#line 7575
    }

#line 7575
    return result_1;
}


#line 10374
static float dot_0(Vector<float, 2>  x_2, Vector<float, 2>  y_2)
{

#line 10401
    return x_2.x * y_2.x + x_2.y * y_2.y;
}


#line 12709
static Vector<float, 4>  lerp_0(Vector<float, 4>  x_3, Vector<float, 4>  y_3, Vector<float, 4>  s_0)
{

#line 12721
    return x_3 + (y_3 - x_3) * s_0;
}


#line 9303
static Vector<int32_t, 2>  clamp_0(Vector<int32_t, 2>  x_4, Vector<int32_t, 2>  minBound_0, Vector<int32_t, 2>  maxBound_0)
{

#line 9321
    return min_0(max_0(x_4, minBound_0), maxBound_0);
}


#line 11426
static Vector<float, 2>  floor_0(Vector<float, 2>  x_5)
{

#line 7569
    Vector<float, 2>  result_2;

#line 7569
    int32_t i_2 = int(0);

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
        result_2[i_2] = (F32_floor((_slang_vector_get_element(x_5, i_2))));

#line 7569
        i_2 = i_2 + int(1);

#line 7569
    }

#line 7569
    return result_2;
}


#line 74 "GripScene.slang"
static Vector<float, 4>  gripSourceTexel_0(Vector<int32_t, 2>  texel_0, Vector<int32_t, 2>  size_0, KernelContext_0 * kernelContext_0)
{
    Vector<float, 4>  c_0 = kernelContext_0->globalParams_0->source_0.Load(Vector<int32_t, 3> (clamp_0(texel_0, Vector<int32_t, 2> (int(0), int(0)), size_0 - Vector<int32_t, 2> (int(1), int(1))).x, clamp_0(texel_0, Vector<int32_t, 2> (int(0), int(0)), size_0 - Vector<int32_t, 2> (int(1), int(1))).y, int(0)));
    if(((kernelContext_0->globalParams_0->uniforms_0->flags_0) & int(4)) != int(0))
    {
        float _S1 = c_0.x;

#line 79
        return Vector<float, 4> (_S1, _S1, _S1, _S1);
    }
    if(((kernelContext_0->globalParams_0->uniforms_0->flags_0) & int(2)) != int(0))
    {
        float _S2 = c_0.w;

#line 83
        return Vector<float, 4> ((Vector<float, 3> {c_0.x, c_0.y, c_0.z} * (Vector<float, 3> )_S2).x, (Vector<float, 3> {c_0.x, c_0.y, c_0.z} * (Vector<float, 3> )_S2).y, (Vector<float, 3> {c_0.x, c_0.y, c_0.z} * (Vector<float, 3> )_S2).z, _S2);
    }
    return c_0;
}


#line 85
static Vector<float, 2>  gripTexCoord_0(uint32_t _S3, Vector<float, 2>  _S4, KernelContext_0 * kernelContext_1)
{

#line 92 "GripKernel.slang"
    if(_S3 >= 16U)
    {
        return (Vector<float, 2> )0.0f;
    }

#line 94
    Vector<float, 4>  _S5 = kernelContext_1->globalParams_0->tile_0->textures_0[_S3].u_0;

#line 94
    Vector<float, 4>  _S6 = kernelContext_1->globalParams_0->tile_0->textures_0[_S3].v_0;


    return Vector<float, 2> (dot_0(Vector<float, 2> {_S5.x, _S5.y}, _S4) + kernelContext_1->globalParams_0->tile_0->textures_0[_S3].u_0.z, dot_0(Vector<float, 2> {_S6.x, _S6.y}, _S4) + kernelContext_1->globalParams_0->tile_0->textures_0[_S3].v_0.z);
}


#line 89 "GripScene.slang"
static Vector<float, 4>  gripSampleSource_0(Vector<float, 2>  point_0, KernelContext_0 * kernelContext_2)
{
    uint32_t width_0;
    uint32_t height_0;
    kernelContext_2->globalParams_0->source_0.GetDimensions(&width_0, &height_0);
    Vector<int32_t, 2>  size_1 = Vector<int32_t, 2> (int32_t(width_0), int32_t(height_0));

#line 94
    Vector<float, 2>  _S7 = gripTexCoord_0(0U, point_0, kernelContext_2);
    Vector<float, 2>  _S8 = Vector<float, 2> {(float)_slang_vector_get_element(size_1, 0), (float)_slang_vector_get_element(size_1, 1)};

#line 95
    Vector<float, 2>  position_0 = _S7 * _S8 - (Vector<float, 2> )0.5f;
    Vector<float, 2>  origin_0 = floor_0(position_0);
    Vector<float, 2>  t_0 = position_0 - origin_0;
    Vector<int32_t, 2>  _S9 = Vector<int32_t, 2> {(int32_t)_slang_vector_get_element(origin_0, 0), (int32_t)_slang_vector_get_element(origin_0, 1)};

#line 98
    Vector<float, 4>  _S10 = gripSourceTexel_0(_S9, size_1, kernelContext_2);

#line 98
    Vector<float, 4>  _S11 = gripSourceTexel_0(_S9 + Vector<int32_t, 2> (int(1), int(0)), size_1, kernelContext_2);

#line 98
    Vector<float, 4>  _S12 = gripSourceTexel_0(_S9 + Vector<int32_t, 2> (int(0), int(1)), size_1, kernelContext_2);

#line 98
    Vector<float, 4>  _S13 = gripSourceTexel_0(_S9 + Vector<int32_t, 2> (int(1), int(1)), size_1, kernelContext_2);

#line 103
    Vector<float, 4>  _S14 = (Vector<float, 4> )t_0.x;

#line 103
    return lerp_0(lerp_0(_S10, _S11, _S14), lerp_0(_S12, _S13, _S14), (Vector<float, 4> )t_0.y);
}


static float gripShapeWeight_0(float shape_0, float halfSide_0, Vector<float, 2>  at_0)
{
    if(shape_0 == 0.0f)
    {

#line 109
        bool _S15;

        if((F32_abs((at_0.x))) <= halfSide_0)
        {

#line 111
            _S15 = (F32_abs((at_0.y))) <= halfSide_0;

#line 111
        }
        else
        {

#line 111
            _S15 = false;

#line 111
        }

#line 111
        float _S16;

#line 111
        if(_S15)
        {

#line 111
            _S16 = 1.0f;

#line 111
        }
        else
        {

#line 111
            _S16 = 0.0f;

#line 111
        }

#line 111
        return _S16;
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
static Vector<float, 4>  gripOver_0(Vector<float, 4>  top_0, Vector<float, 4>  under_0)
{
    return top_0 + under_0 * (Vector<float, 4> )(1.0f - top_0.w);
}


#line 70
static Vector<uint32_t, 2>  gripTileSize_0(KernelContext_0 * kernelContext_3)
{

#line 57 "GripKernel.slang"
    return Vector<uint32_t, 2> (uint32_t(kernelContext_3->globalParams_0->tile_0->destinationBounds_0.z - kernelContext_3->globalParams_0->tile_0->destinationBounds_0.x), uint32_t(kernelContext_3->globalParams_0->tile_0->destinationBounds_0.w - kernelContext_3->globalParams_0->tile_0->destinationBounds_0.y));
}


#line 57
static bool gripInsideTile_0(Vector<uint32_t, 2>  _S17, KernelContext_0 * kernelContext_4)
{

#line 57
    Vector<uint32_t, 2>  _S18 = gripTileSize_0(kernelContext_4);

#line 57
    bool _S19;

#line 65
    if((_S17.x) < (_S18.x))
    {

#line 65
        _S19 = (_S17.y) < (_S18.y);

#line 65
    }
    else
    {

#line 65
        _S19 = false;

#line 65
    }

#line 65
    return _S19;
}


#line 65
static Vector<float, 2>  gripImagePixel_0(Vector<uint32_t, 2>  _S20, KernelContext_0 * kernelContext_5)
{

#line 65
    Vector<float, 4>  d_0 = kernelContext_5->globalParams_0->tile_0->destinationBounds_0;

#line 73
    if(((kernelContext_5->globalParams_0->tile_0->reserved_0) & 1U) != 0U)
    {
        return Vector<float, 2> (d_0.x + float(_S20.x) + 0.5f, d_0.y + float(_S20.y) + 0.5f);
    }
    return Vector<float, 2> (d_0.x + float(_S20.x) + 0.5f, d_0.w - float(_S20.y) - 0.5f);
}


#line 129 "GripScene.slang"
void _gripSceneKernel(void* _S21, void* entryPointParams_0, void* globalParams_1)
{

#line 129
    ComputeThreadVaryingInput * _S22 = (slang_bit_cast<ComputeThreadVaryingInput *>(_S21));

#line 129
    KernelContext_0 kernelContext_6;

#line 129
    (&kernelContext_6)->globalParams_0 = (slang_bit_cast<GlobalParams_0*>(globalParams_1));

#line 129
    Vector<uint32_t, 3>  _S23 = _S22->groupID * Vector<uint32_t, 3> (8U, 8U, 1U) + _S22->groupThreadID;

    Vector<uint32_t, 2>  _S24 = Vector<uint32_t, 2> {_S23.x, _S23.y};

#line 131
    bool _S25 = gripInsideTile_0(_S24, &kernelContext_6);

#line 131
    if(!_S25)
    {
        return;
    }

#line 133
    Vector<float, 2>  _S26 = gripImagePixel_0(_S24, &kernelContext_6);


    Vector<float, 2>  _S27 = _S26 - (Vector<float, 2> )0.5f;
    float _S28 = (&kernelContext_6)->globalParams_0->uniforms_0->frame_0.x;
    float nearPlane_0 = (&kernelContext_6)->globalParams_0->uniforms_0->frame_0.y;
    float farPlane_0 = (&kernelContext_6)->globalParams_0->uniforms_0->frame_0.z;

    Vector<float, 4>  _S29 = (Vector<float, 4> )0.0f;

#line 141
    bool layerApplied_0;

#line 141
    float layerDepth_0;

#line 141
    Vector<float, 4>  layer_0;

    if((((&kernelContext_6)->globalParams_0->uniforms_0->flags_0) & int(1)) != int(0))
    {

#line 143
        Vector<float, 4>  _S30 = (&kernelContext_6)->globalParams_0->uniforms_0->rayPerX_0;

#line 143
        Vector<float, 4>  _S31 = (&kernelContext_6)->globalParams_0->uniforms_0->rayPerY_0;

#line 143
        Vector<float, 4>  _S32 = (&kernelContext_6)->globalParams_0->uniforms_0->rayBase_0;



        Vector<float, 3>  ray_0 = Vector<float, 3> {_S30.x, _S30.y, _S30.z} * (Vector<float, 3> )((_S26.x - (&kernelContext_6)->globalParams_0->uniforms_0->extent_0.x) / (&kernelContext_6)->globalParams_0->uniforms_0->extent_0.z * 2.0f - 1.0f) + Vector<float, 3> {_S31.x, _S31.y, _S31.z} * (Vector<float, 3> )((_S26.y - (&kernelContext_6)->globalParams_0->uniforms_0->extent_0.y) / (&kernelContext_6)->globalParams_0->uniforms_0->extent_0.w * 2.0f - 1.0f) + Vector<float, 3> {_S32.x, _S32.y, _S32.z};
        float _S33 = ray_0.z;

#line 148
        if((F32_abs((_S33))) > 9.999999960041972e-13f)
        {
            float t_1 = - (&kernelContext_6)->globalParams_0->uniforms_0->eye_0.z / _S33;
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
                Vector<float, 4>  _S34 = (&kernelContext_6)->globalParams_0->uniforms_0->eye_0;

                Vector<float, 3>  hit_0 = Vector<float, 3> {_S34.x, _S34.y, _S34.z} + ray_0 * (Vector<float, 3> )t_1;
                float u_1 = hit_0.x / (&kernelContext_6)->globalParams_0->uniforms_0->eye_0.w + 0.5f;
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
                    Vector<float, 4>  _S35 = gripSampleSource_0(Vector<float, 2> ((&kernelContext_6)->globalParams_0->uniforms_0->sourceExtent_0.x + u_1 * (&kernelContext_6)->globalParams_0->uniforms_0->sourceExtent_0.z, (&kernelContext_6)->globalParams_0->uniforms_0->sourceExtent_0.y + v_1 * (&kernelContext_6)->globalParams_0->uniforms_0->sourceExtent_0.w), &kernelContext_6);

#line 156
                    layerDepth_0 = t_1;

#line 156
                    layer_0 = _S35;

#line 156
                }
                else
                {

#line 156
                    layerDepth_0 = 3.00000000549775576e+38f;

#line 156
                    layer_0 = _S29;

#line 156
                }

#line 151
            }
            else
            {

#line 151
                layerDepth_0 = 3.00000000549775576e+38f;

#line 151
                layer_0 = _S29;

#line 151
            }

#line 148
        }
        else
        {

#line 148
            layerDepth_0 = 3.00000000549775576e+38f;

#line 148
            layer_0 = _S29;

#line 148
        }

#line 143
    }
    else
    {

#line 143
        layerDepth_0 = 3.00000000549775576e+38f;

#line 143
        layer_0 = _S29;

#line 143
    }

#line 168
    FixedArray<Vector<float, 2> , 4>  _S36 = { { Vector<float, 2> (0.375f, 0.125f), Vector<float, 2> (0.875f, 0.375f), Vector<float, 2> (0.125f, 0.625f), Vector<float, 2> (0.625f, 0.875f) } };

#line 168
    layerApplied_0 = false;

#line 168
    Vector<float, 4>  accumulated_0 = _S29;

#line 168
    int32_t i_3 = int(0);
    for(;;)
    {

#line 169
        if(i_3 < ((&kernelContext_6)->globalParams_0->uniforms_0->spriteCount_0))
        {
        }
        else
        {

#line 169
            break;
        }
        int32_t _S37 = int(3) * (i_3 / int(4096));

#line 171
        int32_t _S38 = i_3 % int(4096);
        Vector<float, 4>  placement_0 = (&kernelContext_6)->globalParams_0->sprites_0.Load(Vector<int32_t, 3> (Vector<int32_t, 2> (_S37, _S38).x, Vector<int32_t, 2> (_S37, _S38).y, int(0)));
        Vector<float, 4>  turn_0 = (&kernelContext_6)->globalParams_0->sprites_0.Load(Vector<int32_t, 3> (_S37 + int(1), _S38, int(0)));
        float _S39 = placement_0.x;

#line 174
        float _S40 = turn_0.w;

#line 174
        bool _S41;

#line 174
        if((F32_abs((_S26.x - _S39))) > (_S40 / _S28 + 1.0f))
        {

#line 174
            _S41 = true;

#line 174
        }
        else
        {

#line 174
            _S41 = (F32_abs((_S26.y - placement_0.y))) > (_S40 + 1.0f);

#line 174
        }

#line 174
        if(_S41)
        {
            i_3 = i_3 + int(1);

#line 169
            continue;
        }

#line 169
        int32_t k_0 = int(0);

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
            float dx_0 = (_S27.x + _S36[k_0].x - _S39) * _S28;
            float dy_0 = _S27.y + _S36[k_0].y - placement_0.y;
            float _S42 = turn_0.x;

#line 183
            float _S43 = turn_0.y;

            float coverage_1 = coverage_0 + gripShapeWeight_0(turn_0.z, placement_0.z, Vector<float, 2> (dx_0 * _S42 + dy_0 * _S43, dy_0 * _S42 - dx_0 * _S43));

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
        bool _S44;

#line 191
        if(!layerApplied_0)
        {

#line 191
            _S44 = layerDepth_0 > (placement_0.w);

#line 191
        }
        else
        {

#line 191
            _S44 = false;

#line 191
        }

#line 191
        bool layerApplied_1;

#line 191
        Vector<float, 4>  accumulated_1;

#line 191
        if(_S44)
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

#line 197
        Vector<float, 4>  _S45 = gripOver_0((&kernelContext_6)->globalParams_0->sprites_0.Load(Vector<int32_t, 3> (_S37 + int(2), _S38, int(0))) * (Vector<float, 4> )(coverage_0 / 4.0f), accumulated_1);

#line 197
        layerApplied_0 = layerApplied_1;

#line 197
        accumulated_0 = _S45;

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



    if((((&kernelContext_6)->globalParams_0->uniforms_0->flags_0) & int(16)) != int(0))
    {

#line 203
        accumulated_0 = (Vector<float, 4> )accumulated_0.w;

#line 203
    }
    else
    {

        if((((&kernelContext_6)->globalParams_0->uniforms_0->flags_0) & int(8)) != int(0))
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
            Vector<float, 4>  _S46 = accumulated_0;

            float _S47 = accumulated_0.w;

#line 209
            accumulated_0 = Vector<float, 4> ((Vector<float, 3> {_S46.x, _S46.y, _S46.z} / (Vector<float, 3> )_S47).x, (Vector<float, 3> {_S46.x, _S46.y, _S46.z} / (Vector<float, 3> )_S47).y, (Vector<float, 3> {_S46.x, _S46.y, _S46.z} / (Vector<float, 3> )_S47).z, _S47);

#line 207
        }

#line 203
    }

#line 211
    (&kernelContext_6)->globalParams_0->destination_0[_S24] = accumulated_0;
    return;
}

// [numthreads(8, 8, 1)]
SLANG_PRELUDE_EXPORT
void gripSceneKernel_Thread(ComputeThreadVaryingInput* varyingInput, void* entryPointParams, void* globalParams)
{
    _gripSceneKernel(varyingInput, entryPointParams, globalParams);
}
// [numthreads(8, 8, 1)]
SLANG_PRELUDE_EXPORT
void gripSceneKernel_Group(ComputeVaryingInput* varyingInput, void* entryPointParams, void* globalParams)
{
    ComputeThreadVaryingInput threadInput = {};
    threadInput.groupID = varyingInput->startGroupID;
    for (uint32_t y = 0; y < 8; ++y)
    {
        threadInput.groupThreadID.y = y;
        for (uint32_t x = 0; x < 8; ++x)
        {
            threadInput.groupThreadID.x = x;
            _gripSceneKernel(&threadInput, entryPointParams, globalParams);
        }
    }
}
// [numthreads(8, 8, 1)]
SLANG_PRELUDE_EXPORT
void gripSceneKernel(ComputeVaryingInput* varyingInput, void* entryPointParams, void* globalParams)
{
    ComputeVaryingInput vi = *varyingInput;
    ComputeVaryingInput groupVaryingInput = {};
    for (uint32_t z = vi.startGroupID.z; z < vi.endGroupID.z; ++z)
    {
        groupVaryingInput.startGroupID.z = z;
        for (uint32_t y = vi.startGroupID.y; y < vi.endGroupID.y; ++y)
        {
            groupVaryingInput.startGroupID.y = y;
            for (uint32_t x = vi.startGroupID.x; x < vi.endGroupID.x; ++x)
            {
                groupVaryingInput.startGroupID.x = x;
                gripSceneKernel_Group(&groupVaryingInput, entryPointParams, globalParams);
            }
        }
    }
}
