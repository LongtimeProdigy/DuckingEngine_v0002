#ifndef SHADOW_CASCADES_HLSL
#define SHADOW_CASCADES_HLSL
#include "Assert.hlsl"
#include "CommonTexture.hlsl"

#define DK_SHADER_SHADOW_CASCADES
#include "ShaderStructures.h"
#undef DK_SHADER_SHADOW_CASCADES

bool isInsideShadowCascade(float3 uvw)
{
    return all(uvw >= 0.0f) && all(uvw <= 1.0f);
}

float3 convertCascadeCoordinates(float3 cameraRelativePosition, ShadowCascade c)
{
    const float3 local = cameraRelativePosition - c._origin.xyz;
    const float u = 0.5f + 0.5f * dot(local, c._right.xyz) / max(c._right.w, 1e-6f);
    const float v = 0.5f - 0.5f * dot(local, c._up.xyz) / max(c._up.w, 1e-6f);
    const float w = 1.0f - dot(local, c._forward.xyz) / max(c._forward.w, 1e-6f);
    return float3(u, v, w);
}

// 캐스케이드 한 텍셀이 덮는 월드 길이(m)를 반환한다.
float getCascadeTexelWorldSize(ShadowCascade c)
{
    return 2.0f * c._right.w / DK_SHADOW_CASCADE_MAP_SIZE;
}

// 자기 그림자를 막는 상수 깊이 바이어스를 섀도 맵 깊이(0~1) 단위로 반환한다.
float getCascadeDepthBias(ShadowCascade c)
{
    GPUASSERT(c._forward.w >= 1e-6f);
    return DK_SHADOW_DEPTH_BIAS_TEXEL_COUNT * getCascadeTexelWorldSize(c) / c._forward.w;
}

// 샘플 위치의 역방향 깊이를 섀도 맵의 한 텍셀과 바이어스를 적용해 비교하고, 태양광이 가려지면 0, 보이면 1을 반환한다.
float sampleCascadeSunVisibility(float3 uvw, ShadowCascade c)
{
    if (isInsideShadowCascade(uvw) == false)
        return 1.0f;

    const uint2 pixel = min(uint2(uvw.xy * DK_SHADOW_CASCADE_MAP_SIZE), DK_SHADOW_CASCADE_MAP_SIZE - 1u);
    // 빈 텍셀은 역방향 깊이가 0이므로 깊이 비교에서 차폐 없음으로 판정된다.
    const float depth = getTexture(NonUniformResourceIndex(c._depthIndex)).Load(int3(pixel, 0)).x;
    return (uvw.z >= (depth - getCascadeDepthBias(c))) ? 1.0f : 0.0f;
}
// 4x4 텍셀을 쌍선형 가중치의 3x3 PCF로 비교해 가장자리가 부드러운 태양광 가시도(0~1)를 반환한다.
float evaluateCascadeSunVisibility(float3 uvw, ShadowCascade c, bool filtered)
{
    if (filtered == false)
        return sampleCascadeSunVisibility(uvw, c);

    // 4x4 텍셀이 맵 안에 들어오도록 기준 텍셀을 제한합니다.
    const float2 texel = clamp(uvw.xy * DK_SHADOW_CASCADE_MAP_SIZE - 0.5f, 1.0f, DK_SHADOW_CASCADE_MAP_SIZE - 3.0f);
    const float2 base = floor(texel);
    const float2 blend = texel - base;
    const float bias = getCascadeDepthBias(c);
    const Texture2D<float4> depthMap = getTexture(NonUniformResourceIndex(c._depthIndex));
    float visibility = 0.0f;
    [unroll]
    for (uint tap = 0u; tap < 4u; ++tap)
    {
        const uint2 block = uint2(tap & 1u, tap >> 1u);
        // 텍셀 모서리를 Gather하면 그 모서리를 둘러싼 2x2 텍셀을 얻습니다.
        const float4 depths = depthMap.GatherRed(pointSampler, (base + float2(block) * 2.0f) / DK_SHADOW_CASCADE_MAP_SIZE);
        const float4 lit = step(depths - bias, uvw.z);
        const float2 weightX = block.x == 0u ? float2(1.0f - blend.x, 1.0f) : float2(1.0f, blend.x);
        const float2 weightY = block.y == 0u ? float2(1.0f - blend.y, 1.0f) : float2(1.0f, blend.y);
        // Gather 결과는 x=(0,1), y=(1,1), z=(1,0), w=(0,0) 텍셀 순서입니다.
        visibility += dot(lit, float4(weightX.x * weightY.y, weightX.y * weightY.y, weightX.y * weightY.x, weightX.x * weightY.x));
    }
    return visibility / 9.0f;
}
// 해당 위치의 태양광 가시도를 작은 섀도 맵부터 구하고, 경계에서는 더 넓은 캐스케이드의 결과와 섞는다.
float evaluateCascadedSunVisibility(float3 cameraRelativePosition, float3 surfaceNormal, bool filtered)
{
    float visibility = 0.0f;
    float remaining = 1.0f;
    [loop]
    for (uint cascadeIndex = 0u; cascadeIndex < DK_SHADOW_CASCADE_COUNT; ++cascadeIndex)
    {
        const ShadowCascade c = _shadowCascades[cascadeIndex];
        // 텍셀이 클수록, 표면이 태양과 비스듬할수록 법선 방향으로 더 멀리 옮겨 조회합니다. 법선이 0이면 옮기지  않습니다.
        const float sunCosine = dot(surfaceNormal, c._forward.xyz);
        const float sunSine = sqrt(saturate(1.0f - sunCosine * sunCosine));
        const float3 normalOffset = surfaceNormal * (getCascadeTexelWorldSize(c) * _shadowBiasTexelCount * sunSine);
        const float3 uvw = convertCascadeCoordinates(cameraRelativePosition + normalOffset, c);
        if (isInsideShadowCascade(uvw) == false)
            continue;

        const float edge = min(min(uvw.x, 1.0f - uvw.x), min(uvw.y, 1.0f - uvw.y));     // 사각 맵의 네 변 중 가장 가까운 변까지의 거리입니다. 모서리나 변에서는 0, 맵 중앙에서는 0.5
        GPUASSERT(_shadowCascadeBlend >= 0.0f && _shadowCascadeBlend <= 0.5f);
        GPUASSERT(_shadowCascadeBlend >= (4.0f / DK_SHADOW_CASCADE_MAP_SIZE));          // 가장자리에서 안쪽으로 어디까지 블렌딩할지 정합니다. 설정값이 작아도 최소 필터 커널(네 텍셀) 폭을 확보
        const float cascadeLevelWeight = smoothstep(0.0f, _shadowCascadeBlend, edge);   // 가장자리에서는 0, band 이상 안쪽에서는 1
        if (cascadeLevelWeight <= 0.0f)
            continue;

        const float sampleVisibility = evaluateCascadeSunVisibility(uvw, c, filtered);
        const float depthWeight = smoothstep(0.0f, 0.01f, min(uvw.z, 1.0f - uvw.z));    // 캡처의 깊이 앞면과 뒷면에서 0이고, 양쪽 경계에서 각각 깊이의 1% 이상 떨어지면 1
        visibility += remaining * cascadeLevelWeight * lerp(1.0f, sampleVisibility, depthWeight);
        remaining *= 1.0f - cascadeLevelWeight;                                         // 현재 맵이 가져간 몫을 빼고 나머지를 더 큰 맵으로 넘김
        if (remaining <= 0.0f)
            break;
    }

    return visibility + remaining;
}
// 섀도 맵과 그림자 강도를 반영해 해당 위치에서 직접 태양광이 보이는 비율(완전차폐(0)~차폐없음(1))을 반환한다.
float evaluateSurfaceSunVisibility(float3 cameraRelativePosition, float3 surfaceNormal, bool filtered)
{
    if (_shadowCascadesEnabled == 0u || _shadowStrength <= 0.0f)
        return 1.0f;
    GPUASSERT(_shadowBiasTexelCount >= 0.0f);
    return lerp(1.0f, evaluateCascadedSunVisibility(cameraRelativePosition, surfaceNormal, filtered), saturate(_shadowStrength));
}
#endif
