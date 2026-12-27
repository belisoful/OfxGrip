#include "slang-cpp-prelude.h"

#ifdef SLANG_PRELUDE_NAMESPACE
using namespace SLANG_PRELUDE_NAMESPACE;
#endif


#line 14 "Soften.slang"
struct SoftenValues_0
{
    float radius_0;
    float edge_0;
    float curve_0;
    bool hasMatte_0;
};


#line 30 "../../kernels/GripKernel.slang"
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
    SoftenValues_0* values_0;
    GripTile_0* tile_0;
    Texture2D<Vector<float, 4> > source_0;
    Texture2D<Vector<float, 4> > matte_0;
    RWTexture2D<Vector<float, 4> > destination_0;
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


#line 8082
static bool any_0(Vector<bool, 2>  x_1)
{

#line 8082
    bool result_0 = false;

#line 8082
    int32_t i_0 = int(0);

#line 8142
    for(;;)
    {

#line 8142
        if(i_0 < int(2))
        {
        }
        else
        {

#line 8142
            break;
        }

#line 8143
        if(result_0)
        {

#line 8143
            result_0 = true;

#line 8143
        }
        else
        {

#line 8143
            result_0 = (bool((_slang_vector_get_element(x_1, i_0))));

#line 8143
        }

#line 8142
        i_0 = i_0 + int(1);

#line 8142
    }

    return result_0;
}


#line 12691
static float lerp_1(float x_2, float y_1, float s_1)
{

#line 12703
    return x_2 + (y_1 - x_2) * s_1;
}


#line 7674
static Vector<float, 2>  abs_0(Vector<float, 2>  x_3)
{

#line 7569
    Vector<float, 2>  result_1;

#line 7569
    int32_t i_1 = int(0);

#line 7569
    for(;;)
    {

#line 7569
        if(i_1 < int(2))
        {
        }
        else
        {

#line 7569
            break;
        }

#line 7569
        result_1[i_1] = (F32_abs((_slang_vector_get_element(x_3, i_1))));

#line 7569
        i_1 = i_1 + int(1);

#line 7569
    }

#line 7569
    return result_1;
}


#line 15069
static Vector<int32_t, 2>  sign_0(Vector<float, 2>  x_4)
{

#line 7569
    Vector<int32_t, 2>  result_2;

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
        result_2[i_2] = (F32_sign((_slang_vector_get_element(x_4, i_2))));

#line 7569
        i_2 = i_2 + int(1);

#line 7569
    }

#line 7569
    return result_2;
}


#line 11426
static Vector<float, 2>  floor_0(Vector<float, 2>  x_5)
{

#line 7569
    Vector<float, 2>  result_3;

#line 7569
    int32_t i_3 = int(0);

#line 7569
    for(;;)
    {

#line 7569
        if(i_3 < int(2))
        {
        }
        else
        {

#line 7569
            break;
        }

#line 7569
        result_3[i_3] = (F32_floor((_slang_vector_get_element(x_5, i_3))));

#line 7569
        i_3 = i_3 + int(1);

#line 7569
    }

#line 7569
    return result_3;
}


#line 10374
static float dot_0(Vector<float, 2>  x_6, Vector<float, 2>  y_2)
{

#line 10401
    return x_6.x * y_2.x + x_6.y * y_2.y;
}


#line 4235
static Vector<float, 2>  gripTexCoord_0(uint32_t _S1, Vector<float, 2>  _S2, KernelContext_0 * kernelContext_0)
{

#line 92 "../../kernels/GripKernel.slang"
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


#line 32 "Soften.slang"
static Vector<int32_t, 2>  texelAt_0(Texture2D<Vector<float, 4> > image_0, uint32_t index_0, Vector<float, 2>  imagePixel_0, KernelContext_0 * kernelContext_1)
{
    uint32_t width_0;

#line 34
    uint32_t height_0;
    image_0.GetDimensions(&width_0, &height_0);

#line 35
    Vector<float, 2>  _S5 = gripTexCoord_0(index_0, imagePixel_0, kernelContext_1);
    Vector<float, 2>  _S6 = floor_0(_S5 * Vector<float, 2> (float(width_0), float(height_0)));

#line 36
    Vector<int32_t, 2>  _S7 = Vector<int32_t, 2> {(int32_t)_slang_vector_get_element(_S6, 0), (int32_t)_slang_vector_get_element(_S6, 1)};

#line 36
    return _S7;
}


static Vector<float, 4>  texel_0(Texture2D<Vector<float, 4> > image_1, Vector<int32_t, 2>  at_0)
{
    uint32_t width_1;

#line 42
    uint32_t height_1;
    image_1.GetDimensions(&width_1, &height_1);

#line 43
    bool _S8;
    if(any_0(at_0 < ((Vector<int32_t, 2> )int(0))))
    {

#line 44
        _S8 = true;

#line 44
    }
    else
    {

#line 44
        _S8 = (at_0.x) >= int32_t(width_1);

#line 44
    }

#line 44
    if(_S8)
    {

#line 44
        _S8 = true;

#line 44
    }
    else
    {

#line 44
        _S8 = (at_0.y) >= int32_t(height_1);

#line 44
    }

#line 44
    if(_S8)
    {
        return (Vector<float, 4> )0.0f;
    }
    Vector<float, 4>  color_0 = image_1.Load(Vector<int32_t, 3> (at_0.x, at_0.y, int(0)));
    float _S9 = color_0.w;

#line 49
    return Vector<float, 4> ((Vector<float, 3> {color_0.x, color_0.y, color_0.z} * (Vector<float, 3> )_S9).x, (Vector<float, 3> {color_0.x, color_0.y, color_0.z} * (Vector<float, 3> )_S9).y, (Vector<float, 3> {color_0.x, color_0.y, color_0.z} * (Vector<float, 3> )_S9).z, _S9);
}


#line 49
static Vector<uint32_t, 2>  gripTileSize_0(KernelContext_0 * kernelContext_2)
{

#line 57 "../../kernels/GripKernel.slang"
    return Vector<uint32_t, 2> (uint32_t(kernelContext_2->globalParams_0->tile_0->destinationBounds_0.z - kernelContext_2->globalParams_0->tile_0->destinationBounds_0.x), uint32_t(kernelContext_2->globalParams_0->tile_0->destinationBounds_0.w - kernelContext_2->globalParams_0->tile_0->destinationBounds_0.y));
}


#line 57
static bool gripInsideTile_0(Vector<uint32_t, 2>  _S10, KernelContext_0 * kernelContext_3)
{

#line 57
    Vector<uint32_t, 2>  _S11 = gripTileSize_0(kernelContext_3);

#line 57
    bool _S12;

#line 65
    if((_S10.x) < (_S11.x))
    {

#line 65
        _S12 = (_S10.y) < (_S11.y);

#line 65
    }
    else
    {

#line 65
        _S12 = false;

#line 65
    }

#line 65
    return _S12;
}


#line 65
static Vector<float, 2>  gripImagePixel_0(Vector<uint32_t, 2>  _S13, KernelContext_0 * kernelContext_4)
{

#line 65
    Vector<float, 4>  d_0 = kernelContext_4->globalParams_0->tile_0->destinationBounds_0;

#line 73
    if(((kernelContext_4->globalParams_0->tile_0->reserved_0) & 1U) != 0U)
    {
        return Vector<float, 2> (d_0.x + float(_S13.x) + 0.5f, d_0.y + float(_S13.y) + 0.5f);
    }
    return Vector<float, 2> (d_0.x + float(_S13.x) + 0.5f, d_0.w - float(_S13.y) - 0.5f);
}


#line 56 "Soften.slang"
void _fxGripKernel(void* _S14, void* entryPointParams_0, void* globalParams_1)
{

#line 56
    Vector<float, 4>  sum_0;

#line 56
    ComputeThreadVaryingInput * _S15 = (slang_bit_cast<ComputeThreadVaryingInput *>(_S14));

#line 56
    KernelContext_0 kernelContext_5;

#line 56
    (&kernelContext_5)->globalParams_0 = (slang_bit_cast<GlobalParams_0*>(globalParams_1));

#line 56
    Vector<uint32_t, 3>  _S16 = _S15->groupID * Vector<uint32_t, 3> (8U, 8U, 1U) + _S15->groupThreadID;

    Vector<uint32_t, 2>  _S17 = Vector<uint32_t, 2> {_S16.x, _S16.y};

#line 58
    bool _S18 = gripInsideTile_0(_S17, &kernelContext_5);

#line 58
    if(!_S18)
    {
        return;
    }

#line 60
    Vector<float, 2>  _S19 = gripImagePixel_0(_S17, &kernelContext_5);

#line 60
    Vector<int32_t, 2>  _S20 = texelAt_0((&kernelContext_5)->globalParams_0->source_0, 0U, _S19, &kernelContext_5);



    Vector<float, 4>  _S21 = (Vector<float, 4> )0.0f;


    Vector<float, 2>  _S22 = Vector<float, 2> (1.0f, (slang_bit_cast<GlobalParams_0*>(globalParams_1))->tile_0->pixelScale_0.y / (slang_bit_cast<GlobalParams_0*>(globalParams_1))->tile_0->pixelScale_0.x) * (Vector<float, 2> )((&kernelContext_5)->globalParams_0->values_0->radius_0 / 4.0f);

#line 67
    int32_t y_3 = int(-4);

#line 67
    Vector<float, 4>  sum_1 = _S21;

#line 67
    float total_0 = 0.0f;
    for(;;)
    {

#line 68
        if(y_3 <= int(4))
        {
        }
        else
        {

#line 68
            break;
        }

#line 68
        int32_t x_7 = int(-4);

#line 68
        sum_0 = sum_1;

#line 68
        float total_1 = total_0;

        for(;;)
        {

#line 70
            if(x_7 <= int(4))
            {
            }
            else
            {

#line 70
                break;
            }
            int32_t reach_0 = x_7 * x_7 + y_3 * y_3;
            if(reach_0 > int(16))
            {
                x_7 = x_7 + int(1);

#line 70
                continue;
            }

#line 78
            Vector<float, 2>  place_0 = Vector<float, 2> (float(x_7), float(y_3)) * _S22;
            Vector<int32_t, 2>  _S23 = sign_0(place_0);

#line 79
            Vector<float, 2>  _S24 = Vector<float, 2> {(float)_slang_vector_get_element(_S23, 0), (float)_slang_vector_get_element(_S23, 1)};

#line 79
            Vector<float, 2>  offset_0 = _S24 * floor_0(abs_0(place_0) + (Vector<float, 2> )0.5f);

            float weight_0 = lerp_1(1.0f, (&kernelContext_5)->globalParams_0->values_0->edge_0, (F32_pow(((F32_sqrt((float(reach_0)))) / 4.0f), ((&kernelContext_5)->globalParams_0->values_0->curve_0))));
            Vector<int32_t, 2>  _S25 = Vector<int32_t, 2> {(int32_t)_slang_vector_get_element(offset_0, 0), (int32_t)_slang_vector_get_element(offset_0, 1)};
            float total_2 = total_1 + weight_0;

#line 83
            sum_0 = sum_0 + texel_0((&kernelContext_5)->globalParams_0->source_0, _S20 + _S25) * (Vector<float, 4> )weight_0;

#line 83
            total_1 = total_2;

#line 70
            x_7 = x_7 + int(1);

#line 70
        }

#line 68
        y_3 = y_3 + int(1);

#line 68
        sum_1 = sum_0;

#line 68
        total_0 = total_1;

#line 68
    }

#line 86
    Vector<float, 4>  soft_0 = sum_1 / (Vector<float, 4> )total_0;
    if((&kernelContext_5)->globalParams_0->values_0->hasMatte_0)
    {
        Vector<float, 4>  _S26 = texel_0((&kernelContext_5)->globalParams_0->source_0, _S20);

#line 89
        Vector<int32_t, 2>  _S27 = texelAt_0((&kernelContext_5)->globalParams_0->matte_0, 1U, _S19, &kernelContext_5);

#line 89
        sum_0 = lerp_0(_S26, soft_0, (Vector<float, 4> )texel_0((&kernelContext_5)->globalParams_0->matte_0, _S27).w);

#line 87
    }
    else
    {

#line 87
        sum_0 = soft_0;

#line 87
    }



    float _S28 = sum_0.w;

#line 91
    if(_S28 > 0.0f)
    {

#line 91
        Vector<float, 4>  _S29 = sum_0;

#line 91
        sum_1 = Vector<float, 4> ((Vector<float, 3> {_S29.x, _S29.y, _S29.z} / (Vector<float, 3> )_S28).x, (Vector<float, 3> {_S29.x, _S29.y, _S29.z} / (Vector<float, 3> )_S28).y, (Vector<float, 3> {_S29.x, _S29.y, _S29.z} / (Vector<float, 3> )_S28).z, _S28);

#line 91
    }
    else
    {

#line 91
        sum_1 = _S21;

#line 91
    }

#line 91
    (&kernelContext_5)->globalParams_0->destination_0[_S17] = sum_1;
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
