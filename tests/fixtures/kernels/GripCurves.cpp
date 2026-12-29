#include "slang-cpp-prelude.h"

#ifdef SLANG_PRELUDE_NAMESPACE
using namespace SLANG_PRELUDE_NAMESPACE;
#endif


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


#line 1098 "core"
struct GlobalParams_0
{
    GripTile_0* tile_0;
    Texture2D<Vector<float, 4> > source_0;
    Texture2D<Vector<float, 4> > curves_0;
    RWTexture2D<Vector<float, 4> > destination_0;
    SamplerState bilinear_0;
};


#line 1098
struct KernelContext_0
{
    GlobalParams_0* globalParams_0;
};


#line 10374 "hlsl.meta.slang"
static float dot_0(Vector<float, 2>  x_0, Vector<float, 2>  y_0)
{

#line 10401
    return x_0.x * y_0.x + x_0.y * y_0.y;
}


#line 10401
static Vector<uint32_t, 2>  gripTileSize_0(KernelContext_0 * kernelContext_0)
{

#line 57 "../../../kernels/GripKernel.slang"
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


#line 77
static Vector<float, 2>  gripTexCoord_0(uint32_t _S5, Vector<float, 2>  _S6, KernelContext_0 * kernelContext_3)
{

#line 92
    if(_S5 >= 16U)
    {
        return (Vector<float, 2> )0.0f;
    }

#line 94
    Vector<float, 4>  _S7 = kernelContext_3->globalParams_0->tile_0->textures_0[_S5].u_0;

#line 94
    Vector<float, 4>  _S8 = kernelContext_3->globalParams_0->tile_0->textures_0[_S5].v_0;


    return Vector<float, 2> (dot_0(Vector<float, 2> {_S7.x, _S7.y}, _S6) + kernelContext_3->globalParams_0->tile_0->textures_0[_S5].u_0.z, dot_0(Vector<float, 2> {_S8.x, _S8.y}, _S6) + kernelContext_3->globalParams_0->tile_0->textures_0[_S5].v_0.z);
}


#line 24 "GripCurves.slang"
void _fxGripKernel(void* _S9, void* entryPointParams_0, void* globalParams_1)
{

#line 24
    ComputeThreadVaryingInput * _S10 = (slang_bit_cast<ComputeThreadVaryingInput *>(_S9));

#line 24
    KernelContext_0 kernelContext_4;

#line 24
    (&kernelContext_4)->globalParams_0 = (slang_bit_cast<GlobalParams_0*>(globalParams_1));

#line 24
    Vector<uint32_t, 3>  _S11 = _S10->groupID * Vector<uint32_t, 3> (8U, 8U, 1U) + _S10->groupThreadID;

    Vector<uint32_t, 2>  _S12 = Vector<uint32_t, 2> {_S11.x, _S11.y};

#line 26
    bool _S13 = gripInsideTile_0(_S12, &kernelContext_4);

#line 26
    if(!_S13)
    {
        return;
    }

#line 28
    Vector<float, 2>  _S14 = gripImagePixel_0(_S12, &kernelContext_4);

#line 28
    Vector<float, 2>  _S15 = gripTexCoord_0(0U, _S14, &kernelContext_4);


    (&kernelContext_4)->globalParams_0->destination_0[_S12] = Vector<float, 4> ((&kernelContext_4)->globalParams_0->curves_0.SampleLevel((&kernelContext_4)->globalParams_0->bilinear_0, Vector<float, 2> (0.25f, 0.25f), 0.0f).x, (&kernelContext_4)->globalParams_0->curves_0.SampleLevel((&kernelContext_4)->globalParams_0->bilinear_0, Vector<float, 2> (0.25f, 0.75f), 0.0f).x, (&kernelContext_4)->globalParams_0->source_0.SampleLevel((&kernelContext_4)->globalParams_0->bilinear_0, _S15, 0.0f).z, 1.0f);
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
