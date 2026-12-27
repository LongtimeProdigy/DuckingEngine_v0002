#ifndef AMBIENT_OCCLUSION_HLSL
#define AMBIENT_OCCLUSION_HLSL

#include "PostProcessCommon.hlsl"
#include "GBufferCommon.hlsl"

#define DK_SHADER_AMBIENT_OCCLUSION
#include "ShaderStructures.h"
#undef DK_SHADER_AMBIENT_OCCLUSION

cbuffer AmbientOcclusionInputConstants : register(b2)
{
    uint _normalRoughnessIndex;
    uint _depthIndex;
};

// 화면을 가르는 단면 수와, 단면의 한쪽에서 깊이를 읽는 횟수
#define AMBIENT_OCCLUSION_SLICE_COUNT 2u
#define AMBIENT_OCCLUSION_STEP_COUNT 5u

// 픽셀 좌표의 깊이에서 뷰 공간 위치를 복원해 반환한다. 아무것도 그려지지 않은 픽셀은 아주 먼 곳으로 나온다.
float3 loadViewPosition(int2 pixel)
{
    const float depth = getTexture(_depthIndex).Load(int3(pixel, 0)).x;
    const float viewZ = _cameraProjectionMatrix._43 / max(depth - _cameraProjectionMatrix._33, 1e-9f);
    const float2 ndc = (float2(pixel) + 0.5f) / float2(_resolution) * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f);
    return float3(ndc.x / _cameraProjectionMatrix._11, ndc.y / _cameraProjectionMatrix._22, 1.0f) * viewZ;
}

// GTAO(Jimenez 2016). 단면마다 양쪽 지평선 각도를 찾아, 코사인 가중 반구 중 가려지지 않은 비율(0~1)을 x에, 뷰 깊이(m)를 y에 반환한다.
float4 PSMain(VS_OUTPUT input) : SV_Target
{
    const int2 pixel = int2(input.position.xy);
    if (getTexture(_depthIndex).Load(int3(pixel, 0)).x <= 0.0f)
        return float4(1.0f, 0.0f, 0.0f, 0.0f);

    const float3 viewPosition = loadViewPosition(pixel);
    const float radiusPixels = _ambientOcclusionRadius * _cameraProjectionMatrix._22 * 0.5f * float(_resolution.y) / viewPosition.z;
    if (_ambientOcclusionStrength <= 0.0f || radiusPixels < 1.5f)
        return float4(1.0f, viewPosition.z, 0.0f, 0.0f);

    const float3 V = normalize(-viewPosition);
    float3 N = mul(getTexture(_normalRoughnessIndex).Load(int3(pixel, 0)).xyz, (float3x3)_cameraWorldMatrixInv);
    // 양면 잎과 풀의 법선은 카메라 반대쪽을 볼 수 있다.
    N = dot(N, V) < 0.0f ? N - 2.0f * dot(N, V) * V : N;
    N = safeNormal(N);

    // 4x4 픽셀이 서로 다른 회전과 시작 거리를 나눠 맡고, 조명 단계의 4x4 필터가 이를 평균한다.
    const uint2 tile = uint2(pixel) & 3u;
    const float sliceNoise = float((((tile.x + tile.y) & 3u) << 2u) + tile.x) / 16.0f;
    const float stepNoise = float((tile.y - tile.x) & 3u) * 0.25f + 0.125f;
    // 화면을 덮을 만큼 가까운 표면에서 표본 간격이 벌어지지 않게 한다.
    const float samplingRadiusPixels = min(radiusPixels, 0.25f * float(_resolution.y));

    float occlusionFree = 0.0f;
    [loop]
    for (uint sliceIndex = 0u; sliceIndex < AMBIENT_OCCLUSION_SLICE_COUNT; ++sliceIndex)
    {
        float sine, cosine;
        sincos((float(sliceIndex) + sliceNoise) * PI / AMBIENT_OCCLUSION_SLICE_COUNT, sine, cosine);
        const float3 sliceDirection = float3(cosine, sine, 0.0f);
        const float3 orthogonalDirection = sliceDirection - dot(sliceDirection, V) * V;
        const float3 axis = normalize(cross(orthogonalDirection, V));
        const float3 projectedNormal = N - axis * dot(N, axis);
        const float projectedLength = length(projectedNormal);
        if (projectedLength <= 1e-4f)
            continue;

        const float normalAngle = (dot(orthogonalDirection, projectedNormal) < 0.0f ? -1.0f : 1.0f) * acos(saturate(dot(projectedNormal, V) / projectedLength));
        const float2 lowestCosines = cos(normalAngle + float2(0.5f, -0.5f) * PI);
        float2 horizonCosines = lowestCosines;
        [loop]
        for (uint stepIndex = 0u; stepIndex < AMBIENT_OCCLUSION_STEP_COUNT; ++stepIndex)
        {
            const float ratio = (float(stepIndex) + stepNoise) / AMBIENT_OCCLUSION_STEP_COUNT;
            const float2 offset = float2(cosine, -sine) * max(ratio * ratio * samplingRadiusPixels, 1.3f + float(stepIndex));
            [unroll]
            for (uint side = 0u; side < 2u; ++side)
            {
                const int2 samplePixel = int2(floor(input.position.xy + (side == 0u ? offset : -offset)));
                if (any(samplePixel < 0) || any(samplePixel >= int2(_resolution)))
                    continue;

                const float3 delta = loadViewPosition(samplePixel) - viewPosition;
                const float distanceSquared = dot(delta, delta);
                const float weight = saturate(1.5f - 1.5f * distanceSquared / (_ambientOcclusionRadius * _ambientOcclusionRadius));
                const float horizonCosine = lerp(lowestCosines[side], dot(delta, V) * rsqrt(max(distanceSquared, 1e-8f)), weight);
                horizonCosines[side] = max(horizonCosines[side], horizonCosine);
            }
        }
        const float2 horizonAngles = float2(acos(clamp(horizonCosines.x, -1.0f, 1.0f)), -acos(clamp(horizonCosines.y, -1.0f, 1.0f)));
        const float2 arcs = (cos(normalAngle) + 2.0f * horizonAngles * sin(normalAngle) - cos(2.0f * horizonAngles - normalAngle)) * 0.25f;
        occlusionFree += projectedLength * (arcs.x + arcs.y);
    }
    return float4(saturate(occlusionFree / AMBIENT_OCCLUSION_SLICE_COUNT), viewPosition.z, 0.0f, 0.0f);
}
#endif
