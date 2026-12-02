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

float cloudResolvedNoiseWeight(float footprint, float period, uint cellCount)
{
    // 샘플 범위가 노이즈 셀 크기의 절반부터 1.5배까지 커지는 동안 해당 주파수 대역을 줄인다.
    return 1.0f - smoothstep(0.5f, 1.5f, footprint * cellCount / period);
}

float cloudDensity(float3 positionRelative, float height, float volumeFootprint, float weatherFootprint)
{
    const float heightRatio = (height - _cloudBaseHeight) / (_cloudTopHeight - _cloudBaseHeight);
    if (heightRatio <= 0.0f || heightRatio >= 1.0f)
        return 0.0f;

    const float2 worldXZ = getViewPosition().xz + positionRelative.xz - _cloudWindSpeedXZ * _time;
    const float3 weather = getTexture(_cloudWeatherIndex).SampleLevel(bilinearRepeatSampler, worldXZ / _cloudWeatherPeriod, 0.0f).rgb;
    const float weatherWeight = cloudResolvedNoiseWeight(weatherFootprint, _cloudWeatherPeriod, DK_CLOUD_HIGH_FREQUENCY_CELL_COUNT);
    const float weatherCoverage = lerp(weather.b, weather.r, weatherWeight);
    const float coverage = saturate(weatherCoverage + (2.0f * _cloudCoverage - 1.0f));
    if (coverage <= 0.0f)
        return 0.0f;

    // 층적운은 낮고 넓게 유지하고, 적운은 위쪽까지 밀도가 완만하게 줄어들도록 한다.
    const float profile = smoothstep(0.0f, 0.12f, heightRatio) * (1.0f - smoothstep(lerp(0.36f, 0.64f, weather.y), lerp(0.64f, 1.0f, weather.y), heightRatio));
    const float3 cloudPosition = float3(worldXZ.x, height - _cloudBaseHeight, worldXZ.y);
    const Texture3D<float4> noise = getTexture3D(_cloudNoiseIndex);
    const float shapeMean = lerp(DK_CLOUD_WORLEY_MEAN, 1.0f, DK_CLOUD_PERLIN_MEAN);
    const float shapeWeight = cloudResolvedNoiseWeight(volumeFootprint, _cloudShapePeriod, DK_CLOUD_LOW_FREQUENCY_CELL_COUNT);
    const float shapeDetailWeight = cloudResolvedNoiseWeight(volumeFootprint, _cloudShapePeriod, DK_CLOUD_HIGH_FREQUENCY_CELL_COUNT);
    float shape = shapeMean;
    if (shapeWeight > 0.0f)
    {
        const float2 shapeBands = noise.SampleLevel(bilinearRepeatSampler, cloudPosition / _cloudShapePeriod, 0.0f).rb;
        shape = lerp(shapeMean, lerp(shapeBands.y, shapeBands.x, shapeDetailWeight), shapeWeight);
    }
    const float baseDensity = saturate((shape * profile - (1.0f - coverage)) / coverage);
    if (baseDensity <= 0.0f)
        return 0.0f;

    const float erosionWeight = cloudResolvedNoiseWeight(volumeFootprint, _cloudDetailPeriod, DK_CLOUD_MID_FREQUENCY_CELL_COUNT);
    float erosionNoise = DK_CLOUD_WORLEY_MEAN;
    if (erosionWeight > 0.0f)
    {
        const float detailWeight = cloudResolvedNoiseWeight(volumeFootprint, _cloudDetailPeriod, DK_CLOUD_HIGH_FREQUENCY_CELL_COUNT);
        const float2 erosionBands = noise.SampleLevel(bilinearRepeatSampler, cloudPosition / _cloudDetailPeriod, 0.0f).ga;
        erosionNoise = lerp(erosionNoise, lerp(erosionBands.y, erosionBands.x, detailWeight), erosionWeight);
    }
    const float erosion = 0.25f * erosionNoise;
    return saturate((baseDensity - erosion) / (1.0f - erosion));
}

float cloudSunOpticalDepth(float3 positionRelative, float3 sunDirection, float sunRayEnd, float volumeFootprint, float weatherFootprint, uint sunStepCount)
{
    const float4 intervals = cloudRayIntervals(positionRelative, sunDirection, sunRayEnd);
    // 제곱 간격으로 구름에 진입한 직후의 차폐를 더 촘촘히 샘플링한다.
    const float horizontalDirectionLength = length(sunDirection.xz);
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
            columnDensity += cloudDensity(p, atmosphereHeight(p), max(volumeFootprint, sunStepLength), max(weatherFootprint, sunStepLength * horizontalDirectionLength)) * sunStepLength;
        }
    }
    return _cloudExtinction * columnDensity;
}

float sampleCloudSunTransmittance(float3 positionRelative, float height, float3 sunDirection)
{
    if (_cloudShadowEnabled == 0u)
        return 1.0f;

    const float cloudTop = min(_cloudTopHeight, _atmosphereRadius - _densityReferenceRadius);
    const bool belowClouds = height <= _cloudBaseHeight;
    const bool aboveClouds = height >= cloudTop;
    if (aboveClouds && dot(positionRelative - _planetCentre, sunDirection) >= 0.0f)
        return 1.0f;

    const float3 shadowUp = cross(sunDirection, float3(1.0f, 0.0f, 0.0f));
    const float2 uv = float2(positionRelative.x, dot(positionRelative, shadowUp)) / _cloudWeatherPeriod + 0.5f;
    const float2 distanceToEdge = min(uv, 1.0f - uv);
    // 가장자리 두 텍셀에서 맵과 직접 계산을 섞어 카메라가 이동할 때 경계가 드러나지 않게 한다.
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
    const float mapTexelSize = _cloudWeatherPeriod / DK_CLOUD_SHADOW_SIZE;
    const float direct = exp(-cloudSunOpticalDepth(positionRelative, sunDirection, FLOAT_MAX, mapTexelSize, mapTexelSize, cloudSunStepCount / 2u));
    return lerp(direct, cachedTransmittance, mapWeight);
}

#endif
