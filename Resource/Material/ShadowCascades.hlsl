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

float3 reconstructCascadePosition(float3 uvw, ShadowCascade c)
{
    return c._origin.xyz + c._right.xyz * ((2.0f * uvw.x - 1.0f) * c._right.w)
        + c._up.xyz * ((1.0f - 2.0f * uvw.y) * c._up.w) + c._forward.xyz * ((1.0f - uvw.z) * c._forward.w);
}

// 샘플 위치의 역방향 깊이를 섀도 맵의 한 텍셀과 바이어스를 적용해 비교하고, 태양광이 가려지면 0, 보이면 1을 반환한다.
float sampleCascadeSunVisibility(float3 uvw, ShadowCascade c)
{
    if (isInsideShadowCascade(uvw) == false)
        return 1.0f;

    GPUASSERT(c._mapSize >= 1u);
    const uint2 pixel = min(uint2(uvw.xy * c._mapSize), c._mapSize - 1u);
    // 빈 텍셀은 역방향 깊이가 0이므로 깊이 비교에서 차폐 없음으로 판정된다.
    const float depth = getTexture(NonUniformResourceIndex(c._depthIndex)).Load(int3(pixel, 0)).x;
    GPUASSERT(_shadowBias >= 0.f);
    GPUASSERT(c._forward.w >= 1e-6f);
    return (uvw.z >= (depth - _shadowBias / c._forward.w)) ? 1.0f : 0.0f;
}

float evaluateCascadeSunVisibility(float3 uvw, ShadowCascade c, bool filtered)
{
    if (filtered == false)
        return sampleCascadeSunVisibility(uvw, c);

    GPUASSERT(c._mapSize >= 1u);
    const float delta = 0.5f / float(c._mapSize);
    float visibility = 0.0f;
    [unroll]
    for (uint tap = 0u; tap < 4u; ++tap)
    {
        const float2 offset = float2((tap & 1u) ? delta : -delta, (tap & 2u) ? delta : -delta);
        visibility += sampleCascadeSunVisibility(uvw + float3(offset, 0), c);
    }
    return visibility * 0.25f;
}

// 해당 위치의 태양광 가시도를 작은 섀도 맵부터 구하고, 경계에서는 더 넓은 캐스케이드의 결과와 섞는다.
float evaluateCascadedSunVisibility(float3 cameraRelativePosition, bool filtered)
{
    float visibility = 0.0f;
    float remaining = 1.0f;
    [loop]
    for (uint cascadeIndex = 0u; cascadeIndex < DK_SHADOW_CASCADE_COUNT; ++cascadeIndex)
    {
        const ShadowCascade c = _shadowCascades[cascadeIndex];
        const float3 uvw = convertCascadeCoordinates(cameraRelativePosition, c);
        if (isInsideShadowCascade(uvw) == false)
            continue;

        const float edge = min(min(uvw.x, 1.0f - uvw.x), min(uvw.y, 1.0f - uvw.y));     // 사각 맵의 네 변 중 가장 가까운 변까지의 거리입니다. 모서리나 변에서는 0, 맵 중앙에서는 0.5
        GPUASSERT(_shadowCascadeBlend >= 0.0f && _shadowCascadeBlend <= 0.5f);
        GPUASSERT(c._mapSize >= 1.0f);
        GPUASSERT(_shadowCascadeBlend >= (2.0f / float(c._mapSize)));                   // 가장자리에서 안쪽으로 어디까지 블렌딩할지 정합니다. 설정값이 작아도 최소 두 텍셀 폭을 확보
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
float evaluateSurfaceSunVisibility(float3 cameraRelativePosition, bool filtered)
{
    if (_shadowCascadesEnabled == 0u || _shadowStrength <= 0.0f)
        return 1.0f;
    return lerp(1.0f, evaluateCascadedSunVisibility(cameraRelativePosition, filtered), saturate(_shadowStrength));
}
#endif
