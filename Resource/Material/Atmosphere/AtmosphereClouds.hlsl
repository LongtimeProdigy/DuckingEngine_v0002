#ifndef ATMOSPHERE_CLOUDS_HLSL
#define ATMOSPHERE_CLOUDS_HLSL

#include "CommonRendering.hlsl"
#include "CommonTexture.hlsl"
#include "Atmosphere/AtmosphereGeometry.hlsl"

#define DK_SHADER_CLOUD
#include "ShaderStructures.h"
#undef DK_SHADER_CLOUD

// 태양 방향 적분 비용을 제한하면서 구름 입구 근처에는 제곱 간격으로 샘플을 집중시킨다.
static const uint cloudSunStepCount = 8u;

// 구름 입자의 Henyey-Greenstein 위상함수 값 [1/sr]
float cloudPhase(float mu, float anisotropy)
{
    const float denominator = 1.0f + anisotropy * anisotropy - 2.0f * anisotropy * mu;
    return (1.0f - anisotropy * anisotropy) / (4.0f * PI * denominator * sqrt(denominator));
}

// 구름 산란 깊이 1당 시선 방향으로 나가는 태양광 비율 [1/sr]. 단일 산란에 넓은 위상과 완화된 소광(exp(-0.35τ) = T^0.35)의 고차 산란 근사를 더한다.
float cloudSunScatteringPhase(float mu, float cloudSunTransmittance)
{
    const float singleScattering = cloudPhase(mu, 0.8f) * cloudSunTransmittance;
    const float multipleScattering = 0.35f * cloudPhase(mu, 0.35f) * pow(cloudSunTransmittance, 0.35f);
    return singleScattering + multipleScattering;
}

// 광선의 [0, rayEnd]에서 구름층 윗면 안쪽 구간을 구하고, 아랫면 안쪽 구간을 뺀다.
// 한 구름층을 앞뒤로 통과할 때 .xy는 가까운 구간, .zw는 먼 구간의 시작·끝 거리(m)이다.
// 거리는 origin 기준이며 시작과 끝이 같으면 빈 구간이다.
float4 cloudRayIntervals(float3 origin, float3 direction, float rayEnd)
{
    const float outerRadius = min(_densityReferenceRadius + _cloudTopHeight, _atmosphereRadius);
    const float innerRadius = _densityReferenceRadius + _cloudBaseHeight;
    GPUASSERT(outerRadius > innerRadius);
    const float2 outer = rayPlanetSphere(outerRadius, origin, direction);
    if (outer.y <= 0.0f || outer.x >= rayEnd)
        return 0.0f;

    const float end = min(outer.x + outer.y, rayEnd);
    const float2 inner = rayPlanetSphere(innerRadius, origin, direction);
    if (inner.y <= 0.0f || inner.x >= end)
        return float4(outer.x, end, end, end);

    GPUASSERT(outer.x <= inner.x);
    return float4(outer.x, inner.x, min(inner.x + inner.y, end), end);
}

// 카메라 상대 위치에서 높이 분포와 피복률, 가장자리 침식을 반영한 구름 밀도(0~1)를 반환한다.
float cloudDensity(float3 positionRelative, float height)
{
    const float heightRatio = (height - _cloudBaseHeight) / (_cloudTopHeight - _cloudBaseHeight);
    if (heightRatio <= 0.0f || heightRatio >= 1.0f)
        return 0.0f;

    const float2 worldXZ = getViewPosition().xz + positionRelative.xz - _cloudWindSpeedXZ * _time;
    const float2 weather = getTexture(_cloudWeatherIndex).SampleLevel(bilinearRepeatSampler, worldXZ / _cloudWeatherPeriod, 0.0f).rg;
    // 전체 피복률이 0.5일 때 지역값을 유지하고, 0과 1에서는 모든 지역의 피복률을 각각 0과 1로 맞춘다.
    const float coverage = saturate(weather.r + (2.0f * _cloudCoverage - 1.0f));
    if (coverage <= 0.0f)
        return 0.0f;

    const float3 cloudPosition = float3(worldXZ.x, height - _cloudBaseHeight, worldXZ.y);
    const Texture3D<float4> noise = getTexture3D(_cloudNoiseIndex);
    const float shape = noise.SampleLevel(bilinearRepeatSampler, cloudPosition / _cloudShapePeriod, 0.0f).r;

    // 하단 12%에서 부드럽게 나타나고, 구름 유형에 따라 위쪽 감쇠 구간을 36~64%에서 64~100%까지 옮긴다.
    const float bottom = smoothstep(0.0f, 0.12f, heightRatio);
    const float topStart = lerp(0.36f, 0.64f, weather.g);
    const float topEnd = lerp(0.64f, 1.0f, weather.g);
    const float top = 1.0f - smoothstep(topStart, topEnd, heightRatio);
    const float profile = bottom * top;

    const float profiledShape = shape * profile;
    // 문턱 1 - coverage부터 1까지의 폭이 coverage이므로 이 값으로 나누면 최대 밀도 1이 유지된다.
    const float baseDensity = saturate((profiledShape - (1.0f - coverage)) / coverage);
    if (baseDensity <= 0.0f)
        return 0.0f;

    const float erosionNoise = noise.SampleLevel(bilinearRepeatSampler, cloudPosition / _cloudDetailPeriod, 0.0f).g;
    const float erosion = 0.25f * erosionNoise; // 옅은 가장자리만 깎도록 침식 문턱을 최대 0.25로 제한한다.
    return saturate((baseDensity - erosion) / (1.0f - erosion)); // 침식된 정도를 뺀 후에 노멀라이징
}

// 점에서 sunDirection으로 sunRayEnd까지 구름층 안의 광학 깊이 τ = β·∫ρ ds를 구하고, 점 가까이를 촘촘히 보도록 구간마다 sunStepCount개를 제곱 간격으로 적분한다.
float cloudSunOpticalDepth(float3 positionRelative, float3 sunDirection, float sunRayEnd, uint sunStepCount)
{
    const float4 intervals = cloudRayIntervals(positionRelative, sunDirection, sunRayEnd);
    // 제곱 간격으로 구름에 진입한 직후의 차폐를 더 촘촘히 샘플링한다.
    float columnDensity = 0.0f;
    [unroll]
    for (uint intervalIndex = 0; intervalIndex < 2; ++intervalIndex)
    {
        const float start = intervals[intervalIndex * 2];
        const float lengthMetres = intervals[intervalIndex * 2 + 1] - start;
        if (lengthMetres <= 0.0f)
            continue;

        [loop]
        for (uint step = 0; step < sunStepCount; ++step)
        {
            const float u0 = float(step) / sunStepCount;
            const float u1 = float(step + 1u) / sunStepCount;
            const float t0 = lengthMetres * u0 * u0;
            const float t1 = lengthMetres * u1 * u1;
            const float3 p = positionRelative + sunDirection * (start + 0.5f * (t0 + t1));
            const float sunStepLength = t1 - t0;
            columnDensity += cloudDensity(p, atmosphereHeight(p)) * sunStepLength;
        }
    }
    return _cloudExtinction * columnDensity;
}

// 점에서 태양까지 구름이 가린 뒤 남는 빛의 비율(0~1): 그림자 맵을 읽고 맵 가장자리·구름층 안은 직접 적분으로 대신한다.
float sampleCloudSunTransmittance(float3 positionRelative, float heightAtDensity, float3 sunDirection)
{
    if (_cloudShadowEnabled == 0u)
        return 1.0f;

#if 1
    const float cloudTop = min(_cloudTopHeight, _atmosphereRadius - _densityReferenceRadius);
    const bool belowClouds = heightAtDensity <= _cloudBaseHeight;
    const bool aboveClouds = heightAtDensity >= cloudTop;
    // 행성 중심에서 가장 가까운 점을 지난 뒤 광선은 중심에서 계속 멀어지므로 구름층에 다시 들어갈 수 없음
    if (aboveClouds && dot(positionRelative - _planetCentre, sunDirection) >= 0.0f)
        return 1.0f;

    // 구름 그림자맵은 태양이 지구를 내려다 본 평면이기때문에 positionRelative를 해당 평면으로 투영해주어야 한다.
    const float3 shadowUp = cross(sunDirection, float3(1.0f, 0.0f, 0.0f));
    const float2 uv = float2(positionRelative.x, dot(positionRelative, shadowUp)) / _cloudWeatherPeriod + 0.5f;

    const float2 distanceToEdge = min(uv, 1.0f - uv);
    // 가장자리 두 텍셀에서 맵과 직접 계산을 섞어 카메라가 이동할 때 경계가 드러나지 않게 한다.
    // 즉 가장자리 옆 2텍셀 이상은 100% 믿고, 가장자리 바로 옆 2텍셀 정도는 점점 덜 믿고, 맵 밖은 0%입니다.
    const float mapWeight = belowClouds || aboveClouds ? smoothstep(0.5f, 2.5f, min(distanceToEdge.x, distanceToEdge.y) * DK_CLOUD_SHADOW_SIZE) : 0.0f;
    float cachedTransmittance = 1.0f;
    if (mapWeight > 0.0f)
    {
        const float2 halves = getTexture(_cloudShadowIndex).SampleLevel(bilinearRepeatSampler, uv, 0.0f).rg;
        // 층 아래에서는 태양 쪽 구간만 통과하고, 층 바깥에서 안으로 향하면 양쪽 구간을 통과한다.
        cachedTransmittance = belowClouds ? halves.y : halves.x * halves.y;
        if (mapWeight >= 1.0f)
            return cachedTransmittance;
    }

    // 맵 밖이나 구름층 내부에서는 전체 구간 대신 현재 위치 앞의 밀도만 낮은 해상도로 적분한다.
    const float direct = exp(-cloudSunOpticalDepth(positionRelative, sunDirection, FLOAT_MAX, cloudSunStepCount / 2u));
    return lerp(direct, cachedTransmittance, mapWeight);
#else
    return exp(-cloudSunOpticalDepth(positionRelative, sunDirection, FLOAT_MAX, cloudSunStepCount / 2u));
#endif
}

#endif
