#include "slang-cpp-prelude.h"

#ifdef SLANG_PRELUDE_NAMESPACE
using namespace SLANG_PRELUDE_NAMESPACE;
#endif


#line 24 "GripResample.slang"
struct GripResampleUniforms_0
{
    Vector<float, 4>  row0_0;
    Vector<float, 4>  row1_0;
    Vector<float, 4>  row2_0;
    Vector<float, 4>  bounds_0;
    int32_t filterMode_0;
    int32_t grid_0;
    int32_t imageAlpha_0;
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


#line 43
struct GlobalParams_0
{
    GripResampleUniforms_0* uniforms_0;
    GripTile_0* tile_0;
    Texture2D<Vector<float, 4> > image_0;
    RWTexture2D<Vector<float, 4> > destination_0;
    SamplerState bilinear_0;
};


#line 43
struct KernelContext_0
{
    GlobalParams_0* globalParams_0;
};


#line 12709 "hlsl.meta.slang"
static Vector<float, 4>  lerp_0(Vector<float, 4>  x_0, Vector<float, 4>  y_0, Vector<float, 4>  s_0)
{

#line 12721
    return x_0 + (y_0 - x_0) * s_0;
}


#line 10374
static float dot_0(Vector<float, 2>  x_1, Vector<float, 2>  y_1)
{

#line 10401
    return x_1.x * y_1.x + x_1.y * y_1.y;
}


#line 11426
static Vector<float, 2>  floor_0(Vector<float, 2>  x_2)
{

#line 7569
    Vector<float, 2>  result_0;

#line 7569
    int32_t i_0 = int(0);

#line 7569
    for(;;)
    {

#line 7569
        if(i_0 < int(2))
        {
        }
        else
        {

#line 7569
            break;
        }

#line 7569
        result_0[i_0] = (F32_floor((_slang_vector_get_element(x_2, i_0))));

#line 7569
        i_0 = i_0 + int(1);

#line 7569
    }

#line 7569
    return result_0;
}


#line 10374
static float dot_1(Vector<float, 3>  x_3, Vector<float, 3>  y_2)
{

#line 10401
    return x_3.x * y_2.x + x_3.y * y_2.y + x_3.z * y_2.z;
}


#line 10401
static Vector<float, 2>  gripTexCoord_0(uint32_t _S1, Vector<float, 2>  _S2, KernelContext_0 * kernelContext_0)
{

#line 92 "GripKernel.slang"
    if(_S1 >= 16U)
    {
        return (Vector<float, 2> )0.0f;
    }

#line 94
    Vector<float, 4>  _S3 = kernelContext_0->globalParams_0->tile_0->textures_0[_S1].u_0;

#line 94
    Vector<float, 4>  _S4 = kernelContext_0->globalParams_0->tile_0->textures_0[_S1].v_0;


    return Vector<float, 2> (dot_0(Vector<float, 2> {_S3.x, _S3.y}, _S2) + kernelContext_0->globalParams_0->tile_0->textures_0[_S1].u_0.z, dot_0(Vector<float, 2> {_S4.x, _S4.y}, _S2) + kernelContext_0->globalParams_0->tile_0->textures_0[_S1].v_0.z);
}


#line 42 "GripResample.slang"
static Vector<float, 4>  gripResampleTexel_0(Vector<float, 2>  cell_0, KernelContext_0 * kernelContext_1)
{
    float _S5 = cell_0.x;

#line 44
    bool _S6;

#line 44
    if(_S5 < (kernelContext_1->globalParams_0->uniforms_0->bounds_0.x))
    {

#line 44
        _S6 = true;

#line 44
    }
    else
    {

#line 44
        _S6 = (cell_0.y) < (kernelContext_1->globalParams_0->uniforms_0->bounds_0.y);

#line 44
    }

#line 44
    if(_S6)
    {

#line 44
        _S6 = true;

#line 44
    }
    else
    {

#line 44
        _S6 = _S5 >= (kernelContext_1->globalParams_0->uniforms_0->bounds_0.z);

#line 44
    }

#line 44
    if(_S6)
    {

#line 44
        _S6 = true;

#line 44
    }
    else
    {

#line 44
        _S6 = (cell_0.y) >= (kernelContext_1->globalParams_0->uniforms_0->bounds_0.w);

#line 44
    }

#line 44
    if(_S6)
    {
        return (Vector<float, 4> )0.0f;
    }

#line 46
    Vector<float, 2>  _S7 = gripTexCoord_0(0U, cell_0 + (Vector<float, 2> )0.5f, kernelContext_1);

    return kernelContext_1->globalParams_0->image_0.SampleLevel(kernelContext_1->globalParams_0->bilinear_0, _S7, 0.0f);
}


static Vector<float, 4>  gripCubicWeights_0(float t_0)
{
    float t2_0 = t_0 * t_0;
    float t3_0 = t2_0 * t_0;
    float _S8 = 0.5f * t_0;

#line 56
    return Vector<float, 4> (-0.5f * t3_0 + t2_0 - _S8, 1.5f * t3_0 - 2.5f * t2_0 + 1.0f, -1.5f * t3_0 + 2.0f * t2_0 + _S8, 0.5f * t3_0 - 0.5f * t2_0);
}

static Vector<float, 4>  gripResampleAt_0(Vector<float, 2>  position_0, KernelContext_0 * kernelContext_2)
{
    if((kernelContext_2->globalParams_0->uniforms_0->filterMode_0) == int(0))
    {

#line 61
        Vector<float, 4>  _S9 = gripResampleTexel_0(floor_0(position_0), kernelContext_2);

        return _S9;
    }
    Vector<float, 2>  _S10 = position_0 - (Vector<float, 2> )0.5f;

#line 65
    Vector<float, 2>  base_0 = floor_0(_S10);
    Vector<float, 2>  t_1 = _S10 - base_0;
    if((kernelContext_2->globalParams_0->uniforms_0->filterMode_0) == int(1))
    {

#line 67
        Vector<float, 4>  _S11 = gripResampleTexel_0(base_0, kernelContext_2);

#line 67
        Vector<float, 4>  _S12 = gripResampleTexel_0(base_0 + Vector<float, 2> (1.0f, 0.0f), kernelContext_2);

        Vector<float, 4>  _S13 = (Vector<float, 4> )t_1.x;

#line 69
        Vector<float, 4>  low_0 = lerp_0(_S11, _S12, _S13);

#line 69
        Vector<float, 4>  _S14 = gripResampleTexel_0(base_0 + Vector<float, 2> (0.0f, 1.0f), kernelContext_2);

#line 69
        Vector<float, 4>  _S15 = gripResampleTexel_0(base_0 + Vector<float, 2> (1.0f, 1.0f), kernelContext_2);

        return lerp_0(low_0, lerp_0(_S14, _S15, _S13), (Vector<float, 4> )t_1.y);
    }
    Vector<float, 4>  _S16 = gripCubicWeights_0(t_1.x);
    Vector<float, 4>  _S17 = gripCubicWeights_0(t_1.y);
    Vector<float, 4>  _S18 = (Vector<float, 4> )0.0f;

#line 75
    int32_t j_0 = int(0);

#line 75
    Vector<float, 4>  sum_0 = _S18;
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
        int32_t i_1 = int(0);

        for(;;)
        {

#line 78
            if(i_1 < int(4))
            {
            }
            else
            {

#line 78
                break;
            }

#line 78
            Vector<float, 4>  _S19 = gripResampleTexel_0(base_0 + Vector<float, 2> (float(i_1) - 1.0f, float(j_0) - 1.0f), kernelContext_2);

            Vector<float, 4>  sum_1 = sum_0 + _S19 * (Vector<float, 4> )(_slang_vector_get_element(_S16, i_1) * _slang_vector_get_element(_S17, j_0));

#line 78
            i_1 = i_1 + int(1);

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


#line 83
static Vector<uint32_t, 2>  gripTileSize_0(KernelContext_0 * kernelContext_3)
{

#line 57 "GripKernel.slang"
    return Vector<uint32_t, 2> (uint32_t(kernelContext_3->globalParams_0->tile_0->destinationBounds_0.z - kernelContext_3->globalParams_0->tile_0->destinationBounds_0.x), uint32_t(kernelContext_3->globalParams_0->tile_0->destinationBounds_0.w - kernelContext_3->globalParams_0->tile_0->destinationBounds_0.y));
}


#line 57
static bool gripInsideTile_0(Vector<uint32_t, 2>  _S20, KernelContext_0 * kernelContext_4)
{

#line 57
    Vector<uint32_t, 2>  _S21 = gripTileSize_0(kernelContext_4);

#line 57
    bool _S22;

#line 65
    if((_S20.x) < (_S21.x))
    {

#line 65
        _S22 = (_S20.y) < (_S21.y);

#line 65
    }
    else
    {

#line 65
        _S22 = false;

#line 65
    }

#line 65
    return _S22;
}


#line 65
static Vector<float, 2>  gripImagePixel_0(Vector<uint32_t, 2>  _S23, KernelContext_0 * kernelContext_5)
{

#line 65
    Vector<float, 4>  d_0 = kernelContext_5->globalParams_0->tile_0->destinationBounds_0;

#line 73
    if(((kernelContext_5->globalParams_0->tile_0->reserved_0) & 1U) != 0U)
    {
        return Vector<float, 2> (d_0.x + float(_S23.x) + 0.5f, d_0.y + float(_S23.y) + 0.5f);
    }
    return Vector<float, 2> (d_0.x + float(_S23.x) + 0.5f, d_0.w - float(_S23.y) - 0.5f);
}


#line 88 "GripResample.slang"
void _gripResample(void* _S24, void* entryPointParams_0, void* globalParams_1)
{

#line 88
    ComputeThreadVaryingInput * _S25 = (slang_bit_cast<ComputeThreadVaryingInput *>(_S24));

#line 88
    KernelContext_0 kernelContext_6;

#line 88
    (&kernelContext_6)->globalParams_0 = (slang_bit_cast<GlobalParams_0*>(globalParams_1));

#line 88
    Vector<uint32_t, 3>  _S26 = _S25->groupID * Vector<uint32_t, 3> (8U, 8U, 1U) + _S25->groupThreadID;

    Vector<uint32_t, 2>  _S27 = Vector<uint32_t, 2> {_S26.x, _S26.y};

#line 90
    bool _S28 = gripInsideTile_0(_S27, &kernelContext_6);

#line 90
    if(!_S28)
    {
        return;
    }

#line 92
    Vector<float, 2>  _S29 = gripImagePixel_0(_S27, &kernelContext_6);


    float step_0 = 1.0f / float((&kernelContext_6)->globalParams_0->uniforms_0->grid_0);
    Vector<float, 4>  _S30 = (Vector<float, 4> )0.0f;

#line 96
    int32_t j_1 = int(0);

#line 96
    Vector<float, 4>  sum_2 = _S30;
    for(;;)
    {

#line 97
        if(j_1 < ((&kernelContext_6)->globalParams_0->uniforms_0->grid_0))
        {
        }
        else
        {

#line 97
            break;
        }

#line 97
        int32_t i_2 = int(0);

#line 97
        Vector<float, 4>  sum_3 = sum_2;

        for(;;)
        {

#line 99
            if(i_2 < ((&kernelContext_6)->globalParams_0->uniforms_0->grid_0))
            {
            }
            else
            {

#line 99
                break;
            }
            Vector<float, 3>  p_0 = Vector<float, 3> ((_S29 + (Vector<float, 2> (float(i_2), float(j_1)) + (Vector<float, 2> )0.5f) * (Vector<float, 2> )step_0 - (Vector<float, 2> )0.5f).x, (_S29 + (Vector<float, 2> (float(i_2), float(j_1)) + (Vector<float, 2> )0.5f) * (Vector<float, 2> )step_0 - (Vector<float, 2> )0.5f).y, 1.0f);

#line 101
            Vector<float, 4>  _S31 = (&kernelContext_6)->globalParams_0->uniforms_0->row2_0;
            float w_0 = dot_1(Vector<float, 3> {_S31.x, _S31.y, _S31.z}, p_0);
            if(w_0 > 0.0f)
            {

#line 103
                Vector<float, 4>  _S32 = (&kernelContext_6)->globalParams_0->uniforms_0->row0_0;

#line 103
                Vector<float, 4>  _S33 = (&kernelContext_6)->globalParams_0->uniforms_0->row1_0;

#line 103
                Vector<float, 4>  _S34 = gripResampleAt_0(Vector<float, 2> (dot_1(Vector<float, 3> {_S32.x, _S32.y, _S32.z}, p_0), dot_1(Vector<float, 3> {_S33.x, _S33.y, _S33.z}, p_0)) / (Vector<float, 2> )w_0, &kernelContext_6);

#line 103
                sum_3 = sum_3 + _S34;

#line 103
            }

#line 99
            i_2 = i_2 + int(1);

#line 99
        }

#line 97
        j_1 = j_1 + int(1);

#line 97
        sum_2 = sum_3;

#line 97
    }

#line 109
    Vector<float, 4>  sum_4 = sum_2 * (Vector<float, 4> )(step_0 * step_0);
    if(((&kernelContext_6)->globalParams_0->uniforms_0->imageAlpha_0) != int(0))
    {

#line 110
        sum_2 = (Vector<float, 4> )sum_4.x;

#line 110
    }
    else
    {

#line 110
        sum_2 = sum_4;

#line 110
    }

#line 110
    (&kernelContext_6)->globalParams_0->destination_0[_S27] = sum_2;
    return;
}

// [numthreads(8, 8, 1)]
SLANG_PRELUDE_EXPORT
void gripResample_Thread(ComputeThreadVaryingInput* varyingInput, void* entryPointParams, void* globalParams)
{
    _gripResample(varyingInput, entryPointParams, globalParams);
}
// [numthreads(8, 8, 1)]
SLANG_PRELUDE_EXPORT
void gripResample_Group(ComputeVaryingInput* varyingInput, void* entryPointParams, void* globalParams)
{
    ComputeThreadVaryingInput threadInput = {};
    threadInput.groupID = varyingInput->startGroupID;
    for (uint32_t y = 0; y < 8; ++y)
    {
        threadInput.groupThreadID.y = y;
        for (uint32_t x = 0; x < 8; ++x)
        {
            threadInput.groupThreadID.x = x;
            _gripResample(&threadInput, entryPointParams, globalParams);
        }
    }
}
// [numthreads(8, 8, 1)]
SLANG_PRELUDE_EXPORT
void gripResample(ComputeVaryingInput* varyingInput, void* entryPointParams, void* globalParams)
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
                gripResample_Group(&groupVaryingInput, entryPointParams, globalParams);
            }
        }
    }
}
