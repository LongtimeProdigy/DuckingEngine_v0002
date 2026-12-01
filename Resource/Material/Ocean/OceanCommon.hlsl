#ifndef __DEFINE_OCEANCOMMON_HLSL__
#define __DEFINE_OCEANCOMMON_HLSL__

#define DK_SHADER_OCEAN
#include "ShaderStructures.h"
#undef DK_SHADER_OCEAN

float2 ComplexMul(float2 a, float2 b)
{
    return float2(
        a.x * b.x - a.y * b.y, // 결과 실수부: ac - bd
        a.x * b.y + a.y * b.x  // 결과 허수부: ad + bc
    );
}

#endif
