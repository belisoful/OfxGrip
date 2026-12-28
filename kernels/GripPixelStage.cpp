#include "slang-cpp-prelude.h"

#ifdef SLANG_PRELUDE_NAMESPACE
using namespace SLANG_PRELUDE_NAMESPACE;
#endif


#line 25 "GripPixelStage.slang"
struct GripStageUniforms_0
{
    Vector<float, 4>  channels_0;
    float mix_0;
    int32_t operation_0;
    int32_t masked_0;
    int32_t invertMask_0;
    int32_t imageAlpha_0;
    int32_t originalAlpha_0;
    int32_t maskAlpha_0;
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
    GripStageUniforms_0* uniforms_0;
    GripTile_0* tile_0;
    Texture2D<Vector<float, 4> > image_0;
    Texture2D<Vector<float, 4> > original_0;
    Texture2D<Vector<float, 4> > mask_0;
    RWTexture2D<Vector<float, 4> > destination_0;
    SamplerState bilinear_0;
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


#line 46 "GripPixelStage.slang"
static Vector<float, 4>  gripStageTexel_0(Texture2D<Vector<float, 4> > texture_0, Vector<float, 2>  uv_0, int32_t alphaOnly_0, KernelContext_0 * kernelContext_0)
{
    float _S1 = uv_0.x;

#line 48
    bool _S2;

#line 48
    if(_S1 < 0.0f)
    {

#line 48
        _S2 = true;

#line 48
    }
    else
    {

#line 48
        _S2 = (uv_0.y) < 0.0f;

#line 48
    }

#line 48
    if(_S2)
    {

#line 48
        _S2 = true;

#line 48
    }
    else
    {

#line 48
        _S2 = _S1 > 1.0f;

#line 48
    }

#line 48
    if(_S2)
    {

#line 48
        _S2 = true;

#line 48
    }
    else
    {

#line 48
        _S2 = (uv_0.y) > 1.0f;

#line 48
    }

#line 48
    if(_S2)
    {
        return (Vector<float, 4> )0.0f;
    }
    Vector<float, 4>  texel_0 = texture_0.SampleLevel(kernelContext_0->globalParams_0->bilinear_0, uv_0, 0.0f);

#line 52
    Vector<float, 4>  _S3;
    if(alphaOnly_0 != int(0))
    {

#line 53
        _S3 = Vector<float, 4> (0.0f, 0.0f, 0.0f, texel_0.x);

#line 53
    }
    else
    {

#line 53
        _S3 = texel_0;

#line 53
    }

#line 53
    return _S3;
}


#line 53
static Vector<uint32_t, 2>  gripTileSize_0(KernelContext_0 * kernelContext_1)
{

#line 57 "GripKernel.slang"
    return Vector<uint32_t, 2> (uint32_t(kernelContext_1->globalParams_0->tile_0->destinationBounds_0.z - kernelContext_1->globalParams_0->tile_0->destinationBounds_0.x), uint32_t(kernelContext_1->globalParams_0->tile_0->destinationBounds_0.w - kernelContext_1->globalParams_0->tile_0->destinationBounds_0.y));
}


#line 57
static bool gripInsideTile_0(Vector<uint32_t, 2>  _S4, KernelContext_0 * kernelContext_2)
{

#line 57
    Vector<uint32_t, 2>  _S5 = gripTileSize_0(kernelContext_2);

#line 57
    bool _S6;

#line 65
    if((_S4.x) < (_S5.x))
    {

#line 65
        _S6 = (_S4.y) < (_S5.y);

#line 65
    }
    else
    {

#line 65
        _S6 = false;

#line 65
    }

#line 65
    return _S6;
}


#line 65
static Vector<float, 2>  gripImagePixel_0(Vector<uint32_t, 2>  _S7, KernelContext_0 * kernelContext_3)
{

#line 65
    Vector<float, 4>  d_0 = kernelContext_3->globalParams_0->tile_0->destinationBounds_0;

#line 73
    if(((kernelContext_3->globalParams_0->tile_0->reserved_0) & 1U) != 0U)
    {
        return Vector<float, 2> (d_0.x + float(_S7.x) + 0.5f, d_0.y + float(_S7.y) + 0.5f);
    }
    return Vector<float, 2> (d_0.x + float(_S7.x) + 0.5f, d_0.w - float(_S7.y) - 0.5f);
}


#line 77
static Vector<float, 2>  gripTexCoord_0(uint32_t _S8, Vector<float, 2>  _S9, KernelContext_0 * kernelContext_4)
{

#line 92
    if(_S8 >= 16U)
    {
        return (Vector<float, 2> )0.0f;
    }

#line 94
    Vector<float, 4>  _S10 = kernelContext_4->globalParams_0->tile_0->textures_0[_S8].u_0;

#line 94
    Vector<float, 4>  _S11 = kernelContext_4->globalParams_0->tile_0->textures_0[_S8].v_0;


    return Vector<float, 2> (dot_0(Vector<float, 2> {_S10.x, _S10.y}, _S9) + kernelContext_4->globalParams_0->tile_0->textures_0[_S8].u_0.z, dot_0(Vector<float, 2> {_S11.x, _S11.y}, _S9) + kernelContext_4->globalParams_0->tile_0->textures_0[_S8].v_0.z);
}


#line 58 "GripPixelStage.slang"
void _gripPixelStage(void* _S12, void* entryPointParams_0, void* globalParams_1)
{

#line 58
    ComputeThreadVaryingInput * _S13 = (slang_bit_cast<ComputeThreadVaryingInput *>(_S12));

#line 58
    KernelContext_0 kernelContext_5;

#line 58
    (&kernelContext_5)->globalParams_0 = (slang_bit_cast<GlobalParams_0*>(globalParams_1));

#line 58
    Vector<uint32_t, 3>  _S14 = _S13->groupID * Vector<uint32_t, 3> (8U, 8U, 1U) + _S13->groupThreadID;

    Vector<uint32_t, 2>  _S15 = Vector<uint32_t, 2> {_S14.x, _S14.y};

#line 60
    bool _S16 = gripInsideTile_0(_S15, &kernelContext_5);

#line 60
    if(!_S16)
    {
        return;
    }

#line 62
    Vector<float, 2>  _S17 = gripImagePixel_0(_S15, &kernelContext_5);

#line 62
    Vector<float, 2>  _S18 = gripTexCoord_0(0U, _S17, &kernelContext_5);

#line 62
    Vector<float, 4>  _S19 = gripStageTexel_0((&kernelContext_5)->globalParams_0->image_0, _S18, (&kernelContext_5)->globalParams_0->uniforms_0->imageAlpha_0, &kernelContext_5);


    Vector<float, 4>  color_0 = _S19;
    if(((&kernelContext_5)->globalParams_0->uniforms_0->operation_0) == int(1))
    {

#line 66
        Vector<float, 4>  _S20 = color_0;

        Vector<float, 3>  _S21 = Vector<float, 3> {_S20.x, _S20.y, _S20.z} * (Vector<float, 3> )color_0.w;

#line 68
        color_0.x = _S21.x;
        color_0.y = _S21.y;
        color_0.z = _S21.z;

#line 66
    }
    else
    {

        if(((&kernelContext_5)->globalParams_0->uniforms_0->operation_0) == int(2))
        {

#line 70
            Vector<float, 3>  _S22;

            if((color_0.w) > 0.0f)
            {

#line 72
                Vector<float, 4>  _S23 = color_0;

#line 72
                _S22 = Vector<float, 3> {_S23.x, _S23.y, _S23.z} / (Vector<float, 3> )color_0.w;

#line 72
            }
            else
            {

#line 72
                Vector<float, 4>  _S24 = color_0;

#line 72
                _S22 = Vector<float, 3> {_S24.x, _S24.y, _S24.z};

#line 72
            }

#line 72
            Vector<float, 3>  _S25 = _S22;

#line 72
            color_0.x = _S25.x;
            color_0.y = _S25.y;
            color_0.z = _S25.z;

#line 70
        }
        else
        {

            if(((&kernelContext_5)->globalParams_0->uniforms_0->operation_0) >= int(3))
            {

#line 74
                Vector<float, 2>  _S26 = gripTexCoord_0(1U, _S17, &kernelContext_5);

#line 74
                Vector<float, 4>  _S27 = gripStageTexel_0((&kernelContext_5)->globalParams_0->original_0, _S26, (&kernelContext_5)->globalParams_0->uniforms_0->originalAlpha_0, &kernelContext_5);


                float amount_0 = (&kernelContext_5)->globalParams_0->uniforms_0->mix_0;

#line 77
                float amount_1;
                if(((&kernelContext_5)->globalParams_0->uniforms_0->masked_0) != int(0))
                {

#line 78
                    Vector<float, 2>  _S28 = gripTexCoord_0(2U, _S17, &kernelContext_5);

#line 78
                    Vector<float, 4>  _S29 = gripStageTexel_0((&kernelContext_5)->globalParams_0->mask_0, _S28, (&kernelContext_5)->globalParams_0->uniforms_0->maskAlpha_0, &kernelContext_5);

                    float cover_0 = clamp_0(_S29.w, 0.0f, 1.0f);
                    if(((&kernelContext_5)->globalParams_0->uniforms_0->invertMask_0) != int(0))
                    {

#line 81
                        amount_1 = 1.0f - cover_0;

#line 81
                    }
                    else
                    {

#line 81
                        amount_1 = cover_0;

#line 81
                    }

#line 81
                    amount_1 = amount_0 * amount_1;

#line 78
                }
                else
                {

#line 78
                    amount_1 = amount_0;

#line 78
                }

#line 83
                if(((&kernelContext_5)->globalParams_0->uniforms_0->operation_0) == int(3))
                {

                    Vector<float, 4>  weight_0 = (Vector<float, 4> )amount_1 * (&kernelContext_5)->globalParams_0->uniforms_0->channels_0;

                    color_0 = _slang_select(weight_0 == ((Vector<float, 4> )0.0f), _S27,_slang_select(weight_0 == ((Vector<float, 4> )1.0f), color_0,_S27 + (color_0 - _S27) * weight_0));

#line 83
                }
                else
                {

#line 92
                    color_0 = color_0 * (Vector<float, 4> )amount_1 + _S27 * (Vector<float, 4> )(1.0f - color_0.w * amount_1);

#line 83
                }

#line 74
            }

#line 70
        }

#line 66
    }

#line 66
    int32_t alphaOnly_1;

#line 96
    if(((&kernelContext_5)->globalParams_0->uniforms_0->operation_0) == int(4))
    {

#line 96
        alphaOnly_1 = (&kernelContext_5)->globalParams_0->uniforms_0->originalAlpha_0;

#line 96
    }
    else
    {

#line 96
        alphaOnly_1 = (&kernelContext_5)->globalParams_0->uniforms_0->imageAlpha_0;

#line 96
    }

#line 96
    Vector<float, 4>  _S30;
    if(alphaOnly_1 != int(0))
    {

#line 97
        _S30 = (Vector<float, 4> )color_0.w;

#line 97
    }
    else
    {

#line 97
        _S30 = color_0;

#line 97
    }

#line 97
    (&kernelContext_5)->globalParams_0->destination_0[_S15] = _S30;
    return;
}

// [numthreads(8, 8, 1)]
SLANG_PRELUDE_EXPORT
void gripPixelStage_Thread(ComputeThreadVaryingInput* varyingInput, void* entryPointParams, void* globalParams)
{
    _gripPixelStage(varyingInput, entryPointParams, globalParams);
}
// [numthreads(8, 8, 1)]
SLANG_PRELUDE_EXPORT
void gripPixelStage_Group(ComputeVaryingInput* varyingInput, void* entryPointParams, void* globalParams)
{
    ComputeThreadVaryingInput threadInput = {};
    threadInput.groupID = varyingInput->startGroupID;
    for (uint32_t y = 0; y < 8; ++y)
    {
        threadInput.groupThreadID.y = y;
        for (uint32_t x = 0; x < 8; ++x)
        {
            threadInput.groupThreadID.x = x;
            _gripPixelStage(&threadInput, entryPointParams, globalParams);
        }
    }
}
// [numthreads(8, 8, 1)]
SLANG_PRELUDE_EXPORT
void gripPixelStage(ComputeVaryingInput* varyingInput, void* entryPointParams, void* globalParams)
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
                gripPixelStage_Group(&groupVaryingInput, entryPointParams, globalParams);
            }
        }
    }
}
