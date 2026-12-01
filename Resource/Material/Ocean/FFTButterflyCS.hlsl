#ifndef __DEFINE_FFTBUTTERFLY_HLSL__
#define __DEFINE_FFTBUTTERFLY_HLSL__

#include "CommonMathConstant.hlsl"
#include "CommonTexture.hlsl"
#include "Ocean/OceanCommon.hlsl"

cbuffer FFTCB : register(b0)
{
    uint _stage;
    TextureParameter _sourceSRV;
    TextureParameter _targetUAV;
};

void fftButterfly(uint3 id, uint2 axis)
{
    if (id.x >= DK_OCEAN_FFT_SIZE || id.y >= DK_OCEAN_FFT_SIZE || id.z != 0)
        return;

    const uint2 texel = id.xy;
    const uint coordinate = texel.x * axis.x + texel.y * axis.y;
    const int halfSpan = 1u << _stage;
    const uint localIndex = coordinate % (2 * halfSpan);
    const uint2 offset = axis * uint(halfSpan);

    const float angle = -PI2 * (localIndex % halfSpan) / (2.0 * halfSpan);
    float2 weight;
    sincos(angle, weight.y, weight.x);

    Texture2D<float4> source = getTexture(_sourceSRV);
    RWTexture2D<float4> target = getTextureRW(_targetUAV);

    if (localIndex < halfSpan)
    {
        const float2 upper = source[texel].xy;
        const float2 lower = source[texel + offset].xy;
        target[texel] = float4(upper + ComplexMul(weight, lower), 0, 0);
    }
    else
    {
        const float2 upper = source[texel - offset].xy;
        const float2 lower = source[texel].xy;
        target[texel] = float4(upper - ComplexMul(weight, lower), 0, 0);
    }
}

[numthreads(8,8,1)]
void mainHorizontal(uint3 id : SV_DispatchThreadID)
{
    fftButterfly(id, uint2(1u, 0u));
}

[numthreads(8,8,1)]
void mainVertical(uint3 id : SV_DispatchThreadID)
{
    fftButterfly(id, uint2(0u, 1u));
}

#endif
