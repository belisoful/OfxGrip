#include "slang-cpp-prelude.h"

#ifdef SLANG_PRELUDE_NAMESPACE
using namespace SLANG_PRELUDE_NAMESPACE;
#endif


#line 36 "GripScene.slang"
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


#line 29 "GripKernel.slang"
struct GripTileMap_0
{
    Vector<float, 4>  u_0;
    Vector<float, 4>  v_0;
};


#line 41
struct GripTile_0
{
    Vector<float, 4>  destinationBounds_0;
    Vector<float, 2>  pixelScale_0;
    uint32_t textureCount_0;
    uint32_t reserved_0;
    FixedArray<GripTileMap_0, 16>  textures_0;
};


#line 54 "GripScene.slang"
struct GlobalParams_0
{
    GripSceneUniforms_0* uniforms_0;
    GripTile_0* tile_0;
    Texture2D<Vector<float, 4> > source_0;
    Texture2D<Vector<float, 4> > sprites_0;
    RWTexture2D<Vector<float, 4> > destination_0;
    SamplerState bilinear_0;
};


#line 54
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


#line 12709
static Vector<float, 4>  lerp_0(Vector<float, 4>  x_2, Vector<float, 4>  y_2, Vector<float, 4>  s_0)
{

#line 12721
    return x_2 + (y_2 - x_2) * s_0;
}


#line 9303
static Vector<int32_t, 2>  clamp_0(Vector<int32_t, 2>  x_3, Vector<int32_t, 2>  minBound_0, Vector<int32_t, 2>  maxBound_0)
{

#line 9321
    return min_0(max_0(x_3, minBound_0), maxBound_0);
}


#line 11426
static Vector<float, 2>  floor_0(Vector<float, 2>  x_4)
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
        result_2[i_2] = (F32_floor((_slang_vector_get_element(x_4, i_2))));

#line 7569
        i_2 = i_2 + int(1);

#line 7569
    }

#line 7569
    return result_2;
}


#line 10374
static float dot_0(Vector<float, 2>  x_5, Vector<float, 2>  y_3)
{

#line 10401
    return x_5.x * y_3.x + x_5.y * y_3.y;
}


#line 69 "GripScene.slang"
static Vector<float, 4>  gripSourceTexel_0(Vector<int32_t, 2>  texel_0, Vector<int32_t, 2>  size_0, KernelContext_0 * kernelContext_0)
{
    Vector<float, 4>  c_0 = kernelContext_0->globalParams_0->source_0.Load(Vector<int32_t, 3> (clamp_0(texel_0, Vector<int32_t, 2> (int(0), int(0)), size_0 - Vector<int32_t, 2> (int(1), int(1))).x, clamp_0(texel_0, Vector<int32_t, 2> (int(0), int(0)), size_0 - Vector<int32_t, 2> (int(1), int(1))).y, int(0)));
    if(((kernelContext_0->globalParams_0->uniforms_0->flags_0) & int(4)) != int(0))
    {
        float _S1 = c_0.x;

#line 74
        return Vector<float, 4> (_S1, _S1, _S1, _S1);
    }
    if(((kernelContext_0->globalParams_0->uniforms_0->flags_0) & int(2)) != int(0))
    {
        float _S2 = c_0.w;

#line 78
        return Vector<float, 4> ((Vector<float, 3> {c_0.x, c_0.y, c_0.z} * (Vector<float, 3> )_S2).x, (Vector<float, 3> {c_0.x, c_0.y, c_0.z} * (Vector<float, 3> )_S2).y, (Vector<float, 3> {c_0.x, c_0.y, c_0.z} * (Vector<float, 3> )_S2).z, _S2);
    }
    return c_0;
}


#line 80
static Vector<float, 2>  gripTexCoord_0(uint32_t _S3, Vector<float, 2>  _S4, KernelContext_0 * kernelContext_1)
{

#line 81 "GripKernel.slang"
    if(_S3 >= 16U)
    {
        return (Vector<float, 2> )0.0f;
    }

#line 83
    Vector<float, 4>  _S5 = kernelContext_1->globalParams_0->tile_0->textures_0[_S3].u_0;

#line 83
    Vector<float, 4>  _S6 = kernelContext_1->globalParams_0->tile_0->textures_0[_S3].v_0;


    return Vector<float, 2> (dot_0(Vector<float, 2> {_S5.x, _S5.y}, _S4) + kernelContext_1->globalParams_0->tile_0->textures_0[_S3].u_0.z, dot_0(Vector<float, 2> {_S6.x, _S6.y}, _S4) + kernelContext_1->globalParams_0->tile_0->textures_0[_S3].v_0.z);
}


#line 84 "GripScene.slang"
static Vector<float, 4>  gripSampleSource_0(Vector<float, 2>  point_0, KernelContext_0 * kernelContext_2)
{
    uint32_t width_0;
    uint32_t height_0;
    kernelContext_2->globalParams_0->source_0.GetDimensions(&width_0, &height_0);
    Vector<int32_t, 2>  size_1 = Vector<int32_t, 2> (int32_t(width_0), int32_t(height_0));

#line 89
    Vector<float, 2>  _S7 = gripTexCoord_0(0U, point_0, kernelContext_2);
    Vector<float, 2>  _S8 = Vector<float, 2> {(float)_slang_vector_get_element(size_1, 0), (float)_slang_vector_get_element(size_1, 1)};

#line 90
    Vector<float, 2>  position_0 = _S7 * _S8 - (Vector<float, 2> )0.5f;
    Vector<float, 2>  origin_0 = floor_0(position_0);
    Vector<float, 2>  t_0 = position_0 - origin_0;
    Vector<int32_t, 2>  _S9 = Vector<int32_t, 2> {(int32_t)_slang_vector_get_element(origin_0, 0), (int32_t)_slang_vector_get_element(origin_0, 1)};

#line 93
    Vector<float, 4>  _S10 = gripSourceTexel_0(_S9, size_1, kernelContext_2);

#line 93
    Vector<float, 4>  _S11 = gripSourceTexel_0(_S9 + Vector<int32_t, 2> (int(1), int(0)), size_1, kernelContext_2);

#line 93
    Vector<float, 4>  _S12 = gripSourceTexel_0(_S9 + Vector<int32_t, 2> (int(0), int(1)), size_1, kernelContext_2);

#line 93
    Vector<float, 4>  _S13 = gripSourceTexel_0(_S9 + Vector<int32_t, 2> (int(1), int(1)), size_1, kernelContext_2);

#line 98
    Vector<float, 4>  _S14 = (Vector<float, 4> )t_0.x;

#line 98
    return lerp_0(lerp_0(_S10, _S11, _S14), lerp_0(_S12, _S13, _S14), (Vector<float, 4> )t_0.y);
}


#line 63
static Vector<float, 4>  gripOver_0(Vector<float, 4>  top_0, Vector<float, 4>  under_0)
{
    return top_0 + under_0 * (Vector<float, 4> )(1.0f - top_0.w);
}


#line 65
static Vector<uint32_t, 2>  gripTileSize_0(KernelContext_0 * kernelContext_3)
{

#line 54 "GripKernel.slang"
    return Vector<uint32_t, 2> (uint32_t(kernelContext_3->globalParams_0->tile_0->destinationBounds_0.z - kernelContext_3->globalParams_0->tile_0->destinationBounds_0.x), uint32_t(kernelContext_3->globalParams_0->tile_0->destinationBounds_0.w - kernelContext_3->globalParams_0->tile_0->destinationBounds_0.y));
}


#line 54
static bool gripInsideTile_0(Vector<uint32_t, 2>  _S15, KernelContext_0 * kernelContext_4)
{

#line 54
    Vector<uint32_t, 2>  _S16 = gripTileSize_0(kernelContext_4);

#line 54
    bool _S17;

#line 62
    if((_S15.x) < (_S16.x))
    {

#line 62
        _S17 = (_S15.y) < (_S16.y);

#line 62
    }
    else
    {

#line 62
        _S17 = false;

#line 62
    }

#line 62
    return _S17;
}


#line 62
static Vector<float, 2>  gripImagePixel_0(Vector<uint32_t, 2>  _S18, KernelContext_0 * kernelContext_5)
{

#line 62
    Vector<float, 4>  d_0 = kernelContext_5->globalParams_0->tile_0->destinationBounds_0;

#line 70
    if(((kernelContext_5->globalParams_0->tile_0->reserved_0) & 1U) != 0U)
    {
        return Vector<float, 2> (d_0.x + float(_S18.x) + 0.5f, d_0.y + float(_S18.y) + 0.5f);
    }
    return Vector<float, 2> (d_0.x + float(_S18.x) + 0.5f, d_0.w - float(_S18.y) - 0.5f);
}


#line 103 "GripScene.slang"
void _gripSceneKernel(void* _S19, void* entryPointParams_0, void* globalParams_1)
{

#line 103
    bool _S20;

#line 103
    ComputeThreadVaryingInput * _S21 = (slang_bit_cast<ComputeThreadVaryingInput *>(_S19));

#line 103
    KernelContext_0 kernelContext_6;

#line 103
    (&kernelContext_6)->globalParams_0 = (slang_bit_cast<GlobalParams_0*>(globalParams_1));

#line 103
    Vector<uint32_t, 3>  _S22 = _S21->groupID * Vector<uint32_t, 3> (8U, 8U, 1U) + _S21->groupThreadID;

    Vector<uint32_t, 2>  _S23 = Vector<uint32_t, 2> {_S22.x, _S22.y};

#line 105
    bool _S24 = gripInsideTile_0(_S23, &kernelContext_6);

#line 105
    if(!_S24)
    {
        return;
    }

#line 107
    Vector<float, 2>  _S25 = gripImagePixel_0(_S23, &kernelContext_6);


    Vector<float, 2>  _S26 = _S25 - (Vector<float, 2> )0.5f;
    float _S27 = (&kernelContext_6)->globalParams_0->uniforms_0->frame_0.x;
    float nearPlane_0 = (&kernelContext_6)->globalParams_0->uniforms_0->frame_0.y;
    float farPlane_0 = (&kernelContext_6)->globalParams_0->uniforms_0->frame_0.z;

    Vector<float, 4>  _S28 = (Vector<float, 4> )0.0f;

#line 115
    bool layerApplied_0;

#line 115
    float layerDepth_0;

#line 115
    Vector<float, 4>  layer_0;

    if((((&kernelContext_6)->globalParams_0->uniforms_0->flags_0) & int(1)) != int(0))
    {

#line 117
        Vector<float, 4>  _S29 = (&kernelContext_6)->globalParams_0->uniforms_0->rayPerX_0;

#line 117
        Vector<float, 4>  _S30 = (&kernelContext_6)->globalParams_0->uniforms_0->rayPerY_0;

#line 117
        Vector<float, 4>  _S31 = (&kernelContext_6)->globalParams_0->uniforms_0->rayBase_0;



        Vector<float, 3>  ray_0 = Vector<float, 3> {_S29.x, _S29.y, _S29.z} * (Vector<float, 3> )((_S25.x - (&kernelContext_6)->globalParams_0->uniforms_0->extent_0.x) / (&kernelContext_6)->globalParams_0->uniforms_0->extent_0.z * 2.0f - 1.0f) + Vector<float, 3> {_S30.x, _S30.y, _S30.z} * (Vector<float, 3> )((_S25.y - (&kernelContext_6)->globalParams_0->uniforms_0->extent_0.y) / (&kernelContext_6)->globalParams_0->uniforms_0->extent_0.w * 2.0f - 1.0f) + Vector<float, 3> {_S31.x, _S31.y, _S31.z};
        float _S32 = ray_0.z;

#line 122
        if((F32_abs((_S32))) > 9.999999960041972e-13f)
        {
            float t_1 = - (&kernelContext_6)->globalParams_0->uniforms_0->eye_0.z / _S32;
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
                Vector<float, 4>  _S33 = (&kernelContext_6)->globalParams_0->uniforms_0->eye_0;

                Vector<float, 3>  hit_0 = Vector<float, 3> {_S33.x, _S33.y, _S33.z} + ray_0 * (Vector<float, 3> )t_1;
                float u_1 = hit_0.x / (&kernelContext_6)->globalParams_0->uniforms_0->eye_0.w + 0.5f;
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
                    Vector<float, 4>  _S34 = gripSampleSource_0(Vector<float, 2> ((&kernelContext_6)->globalParams_0->uniforms_0->sourceExtent_0.x + u_1 * (&kernelContext_6)->globalParams_0->uniforms_0->sourceExtent_0.z, (&kernelContext_6)->globalParams_0->uniforms_0->sourceExtent_0.y + v_1 * (&kernelContext_6)->globalParams_0->uniforms_0->sourceExtent_0.w), &kernelContext_6);

#line 130
                    layerDepth_0 = t_1;

#line 130
                    layer_0 = _S34;

#line 130
                }
                else
                {

#line 130
                    layerDepth_0 = 3.00000000549775576e+38f;

#line 130
                    layer_0 = _S28;

#line 130
                }

#line 125
            }
            else
            {

#line 125
                layerDepth_0 = 3.00000000549775576e+38f;

#line 125
                layer_0 = _S28;

#line 125
            }

#line 122
        }
        else
        {

#line 122
            layerDepth_0 = 3.00000000549775576e+38f;

#line 122
            layer_0 = _S28;

#line 122
        }

#line 117
    }
    else
    {

#line 117
        layerDepth_0 = 3.00000000549775576e+38f;

#line 117
        layer_0 = _S28;

#line 117
    }

#line 142
    FixedArray<Vector<float, 2> , 4>  _S35 = { { Vector<float, 2> (0.375f, 0.125f), Vector<float, 2> (0.875f, 0.375f), Vector<float, 2> (0.125f, 0.625f), Vector<float, 2> (0.625f, 0.875f) } };

#line 142
    layerApplied_0 = false;

#line 142
    Vector<float, 4>  accumulated_0 = _S28;

#line 142
    int32_t i_3 = int(0);
    for(;;)
    {

#line 143
        if(i_3 < ((&kernelContext_6)->globalParams_0->uniforms_0->spriteCount_0))
        {
        }
        else
        {

#line 143
            break;
        }
        int32_t _S36 = int(3) * (i_3 / int(4096));

#line 145
        int32_t _S37 = i_3 % int(4096);
        Vector<float, 4>  placement_0 = (&kernelContext_6)->globalParams_0->sprites_0.Load(Vector<int32_t, 3> (Vector<int32_t, 2> (_S36, _S37).x, Vector<int32_t, 2> (_S36, _S37).y, int(0)));
        Vector<float, 4>  turn_0 = (&kernelContext_6)->globalParams_0->sprites_0.Load(Vector<int32_t, 3> (_S36 + int(1), _S37, int(0)));
        float _S38 = placement_0.x;

#line 148
        bool _S39;

#line 148
        if((F32_abs((_S25.x - _S38))) > (turn_0.z + 1.0f))
        {

#line 148
            _S39 = true;

#line 148
        }
        else
        {

#line 148
            _S39 = (F32_abs((_S25.y - placement_0.y))) > (turn_0.w + 1.0f);

#line 148
        }

#line 148
        if(_S39)
        {
            i_3 = i_3 + int(1);

#line 143
            continue;
        }

#line 143
        int32_t k_0 = int(0);

#line 143
        int32_t inside_0 = int(0);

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
            float dx_0 = (_S26.x + _S35[k_0].x - _S38) * _S27;
            float dy_0 = _S26.y + _S35[k_0].y - placement_0.y;
            float _S40 = turn_0.x;

#line 157
            float _S41 = turn_0.y;
            float ly_0 = dy_0 * _S40 - dx_0 * _S41;
            float _S42 = placement_0.z;

#line 159
            if((F32_abs((dx_0 * _S40 + dy_0 * _S41))) <= _S42)
            {

#line 159
                _S20 = (F32_abs((ly_0))) <= _S42;

#line 159
            }
            else
            {

#line 159
                _S20 = false;

#line 159
            }

#line 159
            if(_S20)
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
            _S20 = layerDepth_0 > (placement_0.w);

#line 168
        }
        else
        {

#line 168
            _S20 = false;

#line 168
        }

#line 168
        bool layerApplied_1;

#line 168
        Vector<float, 4>  accumulated_1;

#line 168
        if(_S20)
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

#line 174
        Vector<float, 4>  _S43 = gripOver_0((&kernelContext_6)->globalParams_0->sprites_0.Load(Vector<int32_t, 3> (_S36 + int(2), _S37, int(0))) * (Vector<float, 4> )(float(inside_0) / 4.0f), accumulated_1);

#line 174
        layerApplied_0 = layerApplied_1;

#line 174
        accumulated_0 = _S43;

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



    if((((&kernelContext_6)->globalParams_0->uniforms_0->flags_0) & int(16)) != int(0))
    {

#line 180
        accumulated_0 = (Vector<float, 4> )accumulated_0.w;

#line 180
    }
    else
    {

        if((((&kernelContext_6)->globalParams_0->uniforms_0->flags_0) & int(8)) != int(0))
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
            Vector<float, 4>  _S44 = accumulated_0;

            float _S45 = accumulated_0.w;

#line 186
            accumulated_0 = Vector<float, 4> ((Vector<float, 3> {_S44.x, _S44.y, _S44.z} / (Vector<float, 3> )_S45).x, (Vector<float, 3> {_S44.x, _S44.y, _S44.z} / (Vector<float, 3> )_S45).y, (Vector<float, 3> {_S44.x, _S44.y, _S44.z} / (Vector<float, 3> )_S45).z, _S45);

#line 184
        }

#line 180
    }

#line 188
    (&kernelContext_6)->globalParams_0->destination_0[_S23] = accumulated_0;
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
