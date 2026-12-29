#include "slang-cpp-prelude.h"

#ifdef SLANG_PRELUDE_NAMESPACE
using namespace SLANG_PRELUDE_NAMESPACE;
#endif


#line 23 "GripTrail.slang"
struct TrailValues_0
{
    float mix_0;
    Vector<float, 2>  center_0;
    float radius_0;
    float boost_0;
};


#line 30 "../../../kernels/GripKernel.slang"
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


#line 40 "GripTrail.slang"
struct GlobalParams_0
{
    TrailValues_0* values_0;
    GripTile_0* tile_0;
    Texture2D<Vector<float, 4> > source_0;
    Texture2D<Vector<float, 4> > previous_0;
    Texture2D<Vector<float, 4> > ramp_0;
    Texture2D<Vector<float, 4> > stamp_0;
    RWTexture2D<Vector<float, 4> > destination_0;
    SamplerState bilinear_0;
    bool INVERT_0;
};


#line 40
struct KernelContext_0
{
    GlobalParams_0* globalParams_0;
};


#line 9341 "hlsl.meta.slang"
static float clamp_0(float x_0, float minBound_0, float maxBound_0)
{

#line 9353
    return (F32_min(((F32_max((x_0), (minBound_0)))), (maxBound_0)));
}


#line 14946
static float saturate_0(float x_1)
{

#line 14954
    return clamp_0(x_1, 0.0f, 1.0f);
}


#line 10374
static float dot_0(Vector<float, 2>  x_2, Vector<float, 2>  y_0)
{

#line 10401
    return x_2.x * y_0.x + x_2.y * y_0.y;
}


#line 12651
static float length_0(Vector<float, 2>  x_3)
{

#line 12663
    return (F32_sqrt((dot_0(x_3, x_3))));
}


#line 13204
static Vector<float, 2>  max_0(Vector<float, 2>  x_4, Vector<float, 2>  y_1)
{

#line 7575
    Vector<float, 2>  result_0;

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
        result_0[i_0] = (F32_max((_slang_vector_get_element(x_4, i_0)), (_slang_vector_get_element(y_1, i_0))));

#line 7575
        i_0 = i_0 + int(1);

#line 7575
    }

#line 7575
    return result_0;
}


#line 12709
static Vector<float, 4>  lerp_0(Vector<float, 4>  x_5, Vector<float, 4>  y_2, Vector<float, 4>  s_0)
{

#line 12721
    return x_5 + (y_2 - x_5) * s_0;
}


#line 7898
static bool all_0(Vector<bool, 2>  x_6)
{

#line 7898
    bool result_1 = true;

#line 7898
    int32_t i_1 = int(0);

#line 7950
    for(;;)
    {

#line 7950
        if(i_1 < int(2))
        {
        }
        else
        {

#line 7950
            break;
        }

#line 7951
        if(result_1)
        {

#line 7951
            result_1 = (bool((_slang_vector_get_element(x_6, i_1))));

#line 7951
        }
        else
        {

#line 7951
            result_1 = false;

#line 7951
        }

#line 7950
        i_1 = i_1 + int(1);

#line 7950
    }

    return result_1;
}


#line 7952
static Vector<float, 2>  gripTexCoord_0(uint32_t _S1, Vector<float, 2>  _S2, KernelContext_0 * kernelContext_0)
{

#line 92 "../../../kernels/GripKernel.slang"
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


#line 43 "GripTrail.slang"
static Vector<float, 4>  colorAt_0(Texture2D<Vector<float, 4> > image_0, uint32_t index_0, Vector<float, 2>  imagePixel_0, KernelContext_0 * kernelContext_1)
{

#line 43
    Vector<float, 2>  _S5 = gripTexCoord_0(index_0, imagePixel_0, kernelContext_1);

#line 43
    bool _S6;


    if(all_0(_S5 >= ((Vector<float, 2> )0.0f)))
    {

#line 46
        _S6 = all_0(_S5 <= ((Vector<float, 2> )1.0f));

#line 46
    }
    else
    {

#line 46
        _S6 = false;

#line 46
    }

#line 46
    Vector<float, 4>  _S7;

#line 46
    if(_S6)
    {

#line 46
        _S7 = image_0.SampleLevel(kernelContext_1->globalParams_0->bilinear_0, _S5, 0.0f);

#line 46
    }
    else
    {

#line 46
        _S7 = (Vector<float, 4> )0.0f;

#line 46
    }

#line 46
    return _S7;
}


#line 112 "../../../kernels/GripKernel.slang"
static float gripEllipse_0(Vector<float, 2>  imagePixel_1, Vector<float, 2>  center_1, Vector<float, 2>  radii_0)
{
    Vector<float, 2>  r_0 = max_0(radii_0, (Vector<float, 2> )0.00100000004749745f);
    Vector<float, 2>  unit_0 = (imagePixel_1 - center_1) / r_0;
    float reach_0 = length_0(unit_0);
    float slope_0 = length_0(unit_0 / r_0);

#line 117
    float distance_0;
    if(slope_0 > 0.0f)
    {

#line 118
        distance_0 = reach_0 * (reach_0 - 1.0f) / slope_0;

#line 118
    }
    else
    {

#line 118
        distance_0 = - (F32_min((r_0.x), (r_0.y)));

#line 118
    }
    return saturate_0(0.5f - distance_0) * saturate_0(2.0f * (F32_min((radii_0.x), (radii_0.y))));
}


static float gripCircle_0(Vector<float, 2>  imagePixel_2, Vector<float, 2>  center_2, float radius_1)
{
    return gripEllipse_0(imagePixel_2, center_2, (Vector<float, 2> )radius_1);
}


#line 125
static Vector<uint32_t, 2>  gripTileSize_0(KernelContext_0 * kernelContext_2)
{

#line 57
    return Vector<uint32_t, 2> (uint32_t(kernelContext_2->globalParams_0->tile_0->destinationBounds_0.z - kernelContext_2->globalParams_0->tile_0->destinationBounds_0.x), uint32_t(kernelContext_2->globalParams_0->tile_0->destinationBounds_0.w - kernelContext_2->globalParams_0->tile_0->destinationBounds_0.y));
}


#line 57
static bool gripInsideTile_0(Vector<uint32_t, 2>  _S8, KernelContext_0 * kernelContext_3)
{

#line 57
    Vector<uint32_t, 2>  _S9 = gripTileSize_0(kernelContext_3);

#line 57
    bool _S10;

#line 65
    if((_S8.x) < (_S9.x))
    {

#line 65
        _S10 = (_S8.y) < (_S9.y);

#line 65
    }
    else
    {

#line 65
        _S10 = false;

#line 65
    }

#line 65
    return _S10;
}


#line 65
static Vector<float, 2>  gripImagePixel_0(Vector<uint32_t, 2>  _S11, KernelContext_0 * kernelContext_4)
{

#line 65
    Vector<float, 4>  d_0 = kernelContext_4->globalParams_0->tile_0->destinationBounds_0;

#line 73
    if(((kernelContext_4->globalParams_0->tile_0->reserved_0) & 1U) != 0U)
    {
        return Vector<float, 2> (d_0.x + float(_S11.x) + 0.5f, d_0.y + float(_S11.y) + 0.5f);
    }
    return Vector<float, 2> (d_0.x + float(_S11.x) + 0.5f, d_0.w - float(_S11.y) - 0.5f);
}


#line 53 "GripTrail.slang"
void _fxGripKernel(void* _S12, void* entryPointParams_0, void* globalParams_1)
{

#line 53
    ComputeThreadVaryingInput * _S13 = (slang_bit_cast<ComputeThreadVaryingInput *>(_S12));

#line 53
    KernelContext_0 kernelContext_5;

#line 53
    (&kernelContext_5)->globalParams_0 = (slang_bit_cast<GlobalParams_0*>(globalParams_1));

#line 53
    Vector<uint32_t, 3>  _S14 = _S13->groupID * Vector<uint32_t, 3> (8U, 8U, 1U) + _S13->groupThreadID;

    Vector<uint32_t, 2>  _S15 = Vector<uint32_t, 2> {_S14.x, _S14.y};

#line 55
    bool _S16 = gripInsideTile_0(_S15, &kernelContext_5);

#line 55
    if(!_S16)
    {
        return;
    }

#line 57
    Vector<float, 2>  _S17 = gripImagePixel_0(_S15, &kernelContext_5);

#line 57
    Vector<float, 4>  _S18 = colorAt_0((&kernelContext_5)->globalParams_0->source_0, 0U, _S17, &kernelContext_5);

#line 57
    Vector<float, 4>  _S19 = colorAt_0((&kernelContext_5)->globalParams_0->previous_0, 1U, _S17, &kernelContext_5);


    Vector<float, 4>  color_0 = lerp_0(_S18, _S19, (Vector<float, 4> )(&kernelContext_5)->globalParams_0->values_0->mix_0);

#line 60
    Vector<float, 3>  _S20;
    if((&kernelContext_5)->globalParams_0->INVERT_0)
    {

#line 61
        Vector<float, 4>  _S21 = color_0;

#line 61
        _S20 = (Vector<float, 3> )color_0.w - Vector<float, 3> {_S21.x, _S21.y, _S21.z};

#line 61
    }
    else
    {

#line 61
        Vector<float, 4>  _S22 = color_0;

#line 61
        _S20 = Vector<float, 3> {_S22.x, _S22.y, _S22.z} * (Vector<float, 3> )(&kernelContext_5)->globalParams_0->values_0->boost_0;

#line 61
    }

#line 61
    Vector<float, 3>  _S23 = _S20;

#line 61
    color_0.x = _S23.x;
    color_0.y = _S23.y;
    color_0.z = _S23.z;

#line 62
    Vector<float, 4>  _S24 = lerp_0(color_0, (&kernelContext_5)->globalParams_0->ramp_0.SampleLevel((&kernelContext_5)->globalParams_0->bilinear_0, Vector<float, 2> (0.5f, 0.5f), 0.0f), (Vector<float, 4> )gripCircle_0(_S17, (&kernelContext_5)->globalParams_0->values_0->center_0, (&kernelContext_5)->globalParams_0->values_0->radius_0));

#line 62
    color_0 = _S24;

#line 62
    Vector<float, 4>  _S25 = colorAt_0((&kernelContext_5)->globalParams_0->stamp_0, 3U, _S17, &kernelContext_5);

    (&kernelContext_5)->globalParams_0->destination_0[_S15] = _S25 + _S24 * (Vector<float, 4> )(1.0f - _S25.w);
    return;
}

// [numthreads(8, 8, 1)]
SLANG_PRELUDE_EXPORT
void fxGripKernel_Thread(ComputeThreadVaryingInput* varyingInput, void* entryPointParams, void* globalParams)
{
    _fxGripKernel(varyingInput, entryPointParams, globalParams);
}
// [numthreads(8, 8, 1)]
SLANG_PRELUDE_EXPORT
void fxGripKernel_Group(ComputeVaryingInput* varyingInput, void* entryPointParams, void* globalParams)
{
    ComputeThreadVaryingInput threadInput = {};
    threadInput.groupID = varyingInput->startGroupID;
    for (uint32_t y = 0; y < 8; ++y)
    {
        threadInput.groupThreadID.y = y;
        for (uint32_t x = 0; x < 8; ++x)
        {
            threadInput.groupThreadID.x = x;
            _fxGripKernel(&threadInput, entryPointParams, globalParams);
        }
    }
}
// [numthreads(8, 8, 1)]
SLANG_PRELUDE_EXPORT
void fxGripKernel(ComputeVaryingInput* varyingInput, void* entryPointParams, void* globalParams)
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
                fxGripKernel_Group(&groupVaryingInput, entryPointParams, globalParams);
            }
        }
    }
}
