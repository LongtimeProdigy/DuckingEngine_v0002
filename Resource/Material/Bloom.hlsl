#include "PostProcessCommon.hlsl"
#include "Atmosphere/AtmosphereParameters.hlsl"

cbuffer BloomInputConstants : register(b2)
{
    uint _bloomSourceIndex;
    uint _originalHdrIndex;
};

float3 blurBloom(Texture2D<float4> source, int2 pixel, int2 direction, bool extractBright)
{
    const int radius = int(clamp(_bloomRadius, 1.0f, 32.0f));
    // 태양 주변의 흐림이 사각형으로 끊기지 않도록 커널 경계의 가중치를 정확히 0으로 맞춘다.
    const float sigma = max(float(radius) / 6.0f, 0.5f);
    const float inverseVariance = 1.0f / (sigma * sigma);
    const float edgeWeight = exp(-0.5f * radius * radius * inverseVariance);
    float3 sum = float3(0, 0, 0);
    float weightSum = 0;
    const float exposure = exp2(_exposureEV);
    for (int i = -radius; i <= radius; ++i)
    {
        float3 color = max(loadClampedRGBA(source, pixel + direction * i).rgb, 0.0f);
        if (extractBright)
        {
            const float brightness = max(color.r, max(color.g, color.b));
            // Extract once from exposed HDR, retaining unexposed color for final composition.
            const float brightFraction = saturate(1.0f - _bloomThreshold / max(brightness * exposure, 1e-20f));
            color *= brightFraction;
        }
        const float weight = max(exp(-0.5f * i * i * inverseVariance) - edgeWeight, 0.0f);
        sum += color * weight;
        weightSum += weight;
    }
    return sum / weightSum;
}

float4 PSHorizontal(VS_OUTPUT input) : SV_TARGET
{
    const Texture2D<float4> source = getTexture(_bloomSourceIndex);
    const int2 pixel = int2(input.position.xy);
    return float4(blurBloom(source, pixel, int2(1, 0), true), 1);
}

float4 PSVertical(VS_OUTPUT input) : SV_TARGET
{
    const Texture2D<float4> source = getTexture(_bloomSourceIndex);
    const Texture2D<float4> originalHDR = getTexture(_originalHdrIndex);
    const int2 pixel = int2(input.position.xy);
    const float3 bloom = blurBloom(source, pixel, int2(0, 1), false);
    const float4 original = loadClampedRGBA(originalHDR, pixel);
    return float4(max(original.rgb + bloom * _bloomStrength, 0.0f), original.a);
}
