#include "slang-cpp-prelude.h"

#ifdef SLANG_PRELUDE_NAMESPACE
using namespace SLANG_PRELUDE_NAMESPACE;
#endif


#line 12 "GripShapes.slang"
struct ShapeValues_0
{
    Vector<float, 2>  center_0;
    Vector<float, 2>  radii_0;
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


#line 43
struct GlobalParams_0
{
    ShapeValues_0* values_0;
    GripTile_0* tile_0;
    RWTexture2D<Vector<float, 4> > destination_0;
};


#line 43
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


#line 10374
static float dot_0(Vector<float, 2>  x_1, Vector<float, 2>  y_0)
{

#line 10401
    return x_1.x * y_0.x + x_1.y * y_0.y;
}


#line 14946
static float saturate_0(float x_2)
{

#line 14954
    return clamp_0(x_2, 0.0f, 1.0f);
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


#line 13461
static Vector<float, 2>  min_0(Vector<float, 2>  x_5, Vector<float, 2>  y_2)
{

#line 7575
    Vector<float, 2>  result_1;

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
        result_1[i_1] = (F32_min((_slang_vector_get_element(x_5, i_1)), (_slang_vector_get_element(y_2, i_1))));

#line 7575
        i_1 = i_1 + int(1);

#line 7575
    }

#line 7575
    return result_1;
}


#line 102 "../../../kernels/GripKernel.slang"
static float gripRect_0(Vector<float, 2>  imagePixel_0, Vector<float, 2>  corner_0, Vector<float, 2>  oppositeCorner_0)
{


    Vector<float, 2>  overlap_0 = max_0(min_0(imagePixel_0 + (Vector<float, 2> )0.5f, max_0(corner_0, oppositeCorner_0)) - max_0(imagePixel_0 - (Vector<float, 2> )0.5f, min_0(corner_0, oppositeCorner_0)), (Vector<float, 2> )0.0f);
    return overlap_0.x * overlap_0.y;
}



static float gripEllipse_0(Vector<float, 2>  imagePixel_1, Vector<float, 2>  center_1, Vector<float, 2>  radii_1)
{
    Vector<float, 2>  r_0 = max_0(radii_1, (Vector<float, 2> )0.00100000004749745f);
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
    return saturate_0(0.5f - distance_0) * saturate_0(2.0f * (F32_min((radii_1.x), (radii_1.y))));
}


static float gripCircle_0(Vector<float, 2>  imagePixel_2, Vector<float, 2>  center_2, float radius_0)
{
    return gripEllipse_0(imagePixel_2, center_2, (Vector<float, 2> )radius_0);
}


#line 125
static Vector<uint32_t, 2>  gripTileSize_0(KernelContext_0 * kernelContext_0)
{

#line 57
    return Vector<uint32_t, 2> (uint32_t(kernelContext_0->globalParams_0->tile_0->destinationBounds_0.z - kernelContext_0->globalParams_0->tile_0->destinationBounds_0.x), uint32_t(kernelContext_0->globalParams_0->tile_0->destinationBounds_0.w - kernelContext_0->globalParams_0->tile_0->destinationBounds_0.y));
}


#line 57
static bool gripInsideTile_0(Vector<uint32_t, 2>  _S1, KernelContext_0 * kernelContext_1)
{

#line 57
    Vector<uint32_t, 2>  _S2 = gripTileSize_0(kernelContext_1);

#line 57
    bool _S3;

#line 65
    if((_S1.x) < (_S2.x))
    {

#line 65
        _S3 = (_S1.y) < (_S2.y);

#line 65
    }
    else
    {

#line 65
        _S3 = false;

#line 65
    }

#line 65
    return _S3;
}


#line 65
static Vector<float, 2>  gripImagePixel_0(Vector<uint32_t, 2>  _S4, KernelContext_0 * kernelContext_2)
{

#line 65
    Vector<float, 4>  d_0 = kernelContext_2->globalParams_0->tile_0->destinationBounds_0;

#line 73
    if(((kernelContext_2->globalParams_0->tile_0->reserved_0) & 1U) != 0U)
    {
        return Vector<float, 2> (d_0.x + float(_S4.x) + 0.5f, d_0.y + float(_S4.y) + 0.5f);
    }
    return Vector<float, 2> (d_0.x + float(_S4.x) + 0.5f, d_0.w - float(_S4.y) - 0.5f);
}


#line 26 "GripShapes.slang"
void _fxGripKernel(void* _S5, void* entryPointParams_0, void* globalParams_1)
{

#line 26
    ComputeThreadVaryingInput * _S6 = (slang_bit_cast<ComputeThreadVaryingInput *>(_S5));

#line 26
    KernelContext_0 kernelContext_3;

#line 26
    (&kernelContext_3)->globalParams_0 = (slang_bit_cast<GlobalParams_0*>(globalParams_1));

#line 26
    Vector<uint32_t, 3>  _S7 = _S6->groupID * Vector<uint32_t, 3> (8U, 8U, 1U) + _S6->groupThreadID;

    Vector<uint32_t, 2>  _S8 = Vector<uint32_t, 2> {_S7.x, _S7.y};

#line 28
    bool _S9 = gripInsideTile_0(_S8, &kernelContext_3);

#line 28
    if(!_S9)
    {
        return;
    }

#line 30
    Vector<float, 2>  _S10 = gripImagePixel_0(_S8, &kernelContext_3);


    (&kernelContext_3)->globalParams_0->destination_0[_S8] = Vector<float, 4> (gripRect_0(_S10, (&kernelContext_3)->globalParams_0->values_0->center_0, (&kernelContext_3)->globalParams_0->values_0->radii_0), gripCircle_0(_S10, (&kernelContext_3)->globalParams_0->values_0->center_0, (&kernelContext_3)->globalParams_0->values_0->radii_0.y), gripEllipse_0(_S10, (&kernelContext_3)->globalParams_0->values_0->center_0, (&kernelContext_3)->globalParams_0->values_0->radii_0), 1.0f);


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
