#ifndef CANOPY_HLSL
#define CANOPY_HLSL
#include "Assert.hlsl"
#include "CommonTexture.hlsl"
#include "CommonMathConstant.hlsl"

#define DK_SHADER_AMBIENT_OCCLUSION
#include "ShaderStructures.h"
#undef DK_SHADER_AMBIENT_OCCLUSION

// 한 지점 위를 덮은 수관층. 잎은 [_bottomWorldHeight, _topWorldHeight] 사이에 고르게 퍼져 있다고 본다.
struct CanopyLayer
{
    float _opticalDepth;        // 수관을 수직으로 지날 때의 광학 깊이
    float _bottomWorldHeight;
    float _topWorldHeight;
};

// 하늘빛이 수관 사이로 도달하는 비율(0~1)
struct CanopySkyVisibility
{
    float _normal;              // 법선 쪽 반구
    float _backNormal;          // 법선 반대쪽 반구. 잎을 투과해 들어오는 빛에 쓴다.
    float _reflection;          // 정반사 방향 주변
};

// 수관 지도에서 월드 위치 위의 수관층을 읽어 반환한다. 수관이 없으면 광학 깊이가 0이다.
CanopyLayer sampleCanopyLayer(float2 worldXZ, float mipLevel)
{
    CanopyLayer layer = (CanopyLayer)0;
    const float2 uv = (worldXZ - float2(_canopyMap._originWorldX, _canopyMap._originWorldZ)) / _canopyMap._worldSize;
    if (any(uv <= 0.0f) || any(uv >= 1.0f))
        return layer;

    // G와 B는 R을 곱해 저장한 높이라, 잎이 없는 이웃과 섞여도 R로 나누면 잎이 있는 곳의 높이가 남는다.
    const float3 encoded = getTexture(_canopyMap._textureIndex).SampleLevel(bilinearRepeatSampler, uv, mipLevel).rgb;
    if (encoded.r <= 1e-3f)
        return layer;

    layer._opticalDepth = encoded.r * _canopyMap._maximumOpticalDepth;
    layer._bottomWorldHeight = _canopyMap._baseWorldHeight + encoded.g / encoded.r * _canopyMap._worldHeightRange;
    layer._topWorldHeight = _canopyMap._baseWorldHeight + encoded.b / encoded.r * _canopyMap._worldHeightRange;
    return layer;
}

// 높이가 startWorldHeight에서 endWorldHeight로 올라가는 길이 segmentLength의 구간이 수관층에서 겪는 광학 깊이를 반환한다.
float canopySegmentOpticalDepth(CanopyLayer layer, float startWorldHeight, float endWorldHeight, float segmentLength)
{
    const float overlap = min(endWorldHeight, layer._topWorldHeight) - max(startWorldHeight, layer._bottomWorldHeight);
    if (layer._opticalDepth <= 0.0f || overlap <= 0.0f)
        return 0.0f;

    const float thickness = max(layer._topWorldHeight - layer._bottomWorldHeight, 1.0f);
    return layer._opticalDepth / thickness * segmentLength * overlap / (endWorldHeight - startWorldHeight);
}

// 월드 위치 바로 위의 수관이 하늘빛을 통과시키는 비율(0~1)을 반환한다.
float evaluateCanopyZenithTransmittance(float3 worldPosition)
{
    if (_canopyOcclusionEnabled == 0u)
        return 1.0f;

    const CanopyLayer layer = sampleCanopyLayer(worldPosition.xz, 1.0f);
    const float topWorldHeight = max(layer._topWorldHeight, worldPosition.y + 0.01f);
    return exp(-canopySegmentOpticalDepth(layer, worldPosition.y, topWorldHeight, topWorldHeight - worldPosition.y));
}

// 월드 위치에서 하늘 여덟 방향으로 수관을 지나는 광선을 적분해, 법선과 반사 방향에서 본 하늘빛 도달 비율을 반환한다.
CanopySkyVisibility evaluateCanopySkyVisibility(float3 worldPosition, float3 normal, float3 reflection)
{
    CanopySkyVisibility visibility;
    visibility._normal = 1.0f;
    visibility._backNormal = 1.0f;
    visibility._reflection = 1.0f;
    if (_canopyOcclusionEnabled == 0u)
        return visibility;

    const uint directionCount = 8u;
    // 가장 낮은 광선(고도 22도)이 끝에서 약 26 m 올라가므로 가장 높은 나무의 꼭대기를 지난다.
    const float segmentEnds[4] = { 5.0f, 14.0f, 32.0f, 70.0f };
    float3 transmittedWeights = 0.0f;
    float3 totalWeights = 0.0f;
    [unroll]
    for (uint directionIndex = 0u; directionIndex < directionCount; ++directionIndex)
    {
        // 천정 하나, 고도 55도 셋, 고도 22도 넷. solidAngle은 각 방향이 대표하는 반구의 비율이다.
        const bool isZenith = directionIndex == 0u;
        const bool isHigh = directionIndex >= 1u && directionIndex <= 3u;
        const float azimuth = isHigh ? float(directionIndex - 1u) * PI2 / 3.0f : (float(directionIndex) - 3.5f) * PI2 / 4.0f;
        const float2 elevation = isZenith ? float2(0.0f, 1.0f) : isHigh ? float2(0.5736f, 0.8192f) : float2(0.9272f, 0.3746f);
        const float solidAngle = isZenith ? 0.06f : isHigh ? 0.34f / 3.0f : 0.60f / 4.0f;
        const float3 direction = float3(cos(azimuth) * elevation.x, elevation.y, sin(azimuth) * elevation.x);

        float opticalDepth = 0.0f;
        float segmentStart = 0.0f;
        [unroll]
        for (uint segmentIndex = 0u; segmentIndex < 4u; ++segmentIndex)
        {
            const float segmentLength = segmentEnds[segmentIndex] - segmentStart;
            const float3 middle = worldPosition + direction * (segmentStart + 0.5f * segmentLength);
            const float halfHeight = 0.5f * direction.y * segmentLength;
            opticalDepth += canopySegmentOpticalDepth(sampleCanopyLayer(middle.xz, float(segmentIndex) * 0.5f), middle.y - halfHeight, middle.y + halfHeight, segmentLength);
            segmentStart = segmentEnds[segmentIndex];
        }

        const float normalCosine = dot(normal, direction);
        const float reflectionCosine = saturate(0.5f + 0.5f * dot(reflection, direction));
        // 0.1은 지면 쪽을 향한 면도 주변 수관만큼 어두워지게 하는 최소 가중치다.
        const float3 weights = solidAngle * float3(max(normalCosine, 0.0f) + 0.1f, max(-normalCosine, 0.0f) + 0.1f, pow(reflectionCosine, 6.0f) + 1e-3f);
        transmittedWeights += weights * exp(-opticalDepth);
        totalWeights += weights;
    }
    const float3 ratios = transmittedWeights / totalWeights;
    visibility._normal = ratios.x;
    visibility._backNormal = ratios.y;
    visibility._reflection = ratios.z;
    return visibility;
}

#endif
