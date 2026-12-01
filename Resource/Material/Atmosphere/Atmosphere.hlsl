#ifndef __DEFINE_ATMOSPHERE_HLSL__
#define __DEFINE_ATMOSPHERE_HLSL__

#if ATMOSPHERE_PREVIEW_PASS
#define ATMOSPHERE_FORCE_LUT
#endif

#include "CommonRendering.hlsl"
#include "CommonTexture.hlsl"
#include "GridHash.hlsl"
#include "Atmosphere/AtmosphereParameters.hlsl"
#include "Atmosphere/AtmosphereTransmittance.hlsl"
#include "Atmosphere/AtmosphereSurfaceBounce.hlsl"
#include "Atmosphere/AtmosphereMultipleScattering.hlsl"

#define DK_SHADER_CLOUD
#include "ShaderStructures.h"
#undef DK_SHADER_CLOUD

cbuffer AtmosphereInputConstants : register(b2)
{
    uint _materialIndex;
    uint _lightingIndex;
    uint _sceneDepthIndex;
};

struct AtmosphereSegment
{
    float3 transmittance;
    float3 inScattering;
    uint limitReached;
    uint workNodes;
};

struct VS_INPUT
{
    float2 position : POSITION;
};

struct VS_OUTPUT
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

VS_OUTPUT VSMain(VS_INPUT input)
{
    VS_OUTPUT output = (VS_OUTPUT)0;
    output.position = float4(input.position, 0, 1);
    output.uv = ((input.position) + 1) / 2;
    output.uv.y = 1 - output.uv.y;
    return output;
}

AtmosphereSegment atmosphereIdentity()
{
    AtmosphereSegment result;
    result.transmittance = float3(1, 1, 1);
    result.inScattering = float3(0, 0, 0);
    result.limitReached = 0u;
    result.workNodes = 0u;
    return result;
}

AtmosphereSegment composeAtmosphereIntervals(AtmosphereSegment nearPart, AtmosphereSegment farPart)
{
    AtmosphereSegment result;
    result.transmittance = nearPart.transmittance * farPart.transmittance;
    result.inScattering = nearPart.inScattering + nearPart.transmittance * farPart.inScattering;    // 멀리있던 inScattering은 앞(near)의 transmittance에 영향을 받기떄문에 곱해야함
    result.limitReached = nearPart.limitReached | farPart.limitReached;
    result.workNodes = nearPart.workNodes + farPart.workNodes;
    return result;
}

// 광선의 [0, rayEnd]에서 구름층 윗면 안쪽 구간을 구하고, 아랫면 안쪽 구간을 뺀다.
// 한 구름층을 앞뒤로 통과할 때 .xy는 가까운 구간, .zw는 먼 구간의 시작·끝 거리(m)이다.
// 거리는 origin 기준이며 시작과 끝이 같으면 빈 구간이다.
float4 cloudRayIntervals(float3 origin, float3 direction, float rayEnd)
{
    const float2 outer = raySphere(_planetCentre, _densityReferenceRadius + _cloudTopHeight, origin, direction);
    if (outer.y <= 0.0f || outer.x >= rayEnd)
        return 0.0f;

    const float end = min(outer.x + outer.y, rayEnd);
    const float2 inner = raySphere(_planetCentre, _densityReferenceRadius + _cloudBaseHeight, origin, direction);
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

float cloudSunOpticalDepth(float3 positionRelative, float3 sunDirection, float sunRayEnd, float volumeFootprint, float weatherFootprint)
{
    const float4 intervals = cloudRayIntervals(positionRelative, sunDirection, sunRayEnd);
    // 샘플 수를 제한하고 제곱 간격으로 가까운 차폐를 더 촘촘히 샘플링한다.
    static const uint sunStepCount = 8u;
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

float cloudPhase(float mu, float anisotropy)
{
    const float denominator = 1.0f + anisotropy * anisotropy - 2.0f * anisotropy * mu;
    return (1.0f - anisotropy * anisotropy) / (4.0f * PI * denominator * sqrt(denominator));
}

// origin, direction, start, end, offset으로 구한 한 점의 sun direct + multiple inscattering + surfpace inscattering과 투과율 구합니다.
AtmosphereSegment evaluateAtmosphereInterval(float3 origin, float3 direction, float start, float end, float3 sunDir, float phaseR, float phaseM, bool allowReference = true, bool integrateClouds = false, float sampleOffset = 0.0f)
{
    AtmosphereSegment result = atmosphereIdentity();

    const float segmentLength = end - start;
    const float3 samplePoint = origin + direction * (0.5f * (start + end) + segmentLength * sampleOffset);
    const float height = atmosphereHeight(samplePoint);
    GPUASSERT(height <= (_atmosphereRadius - _densityReferenceRadius), float4(length(samplePoint), (start + end) * 0.5, 0, 0));

    const float4 segmentDensity = atmosphereDensity(height) * segmentLength;
    const float cameraDistance = integrateClouds ? length(samplePoint) : 0.0f;
    const float pixelFootprint = 2.0f * getFOVTangent() * cameraDistance / float(_resolution.y);
    const float cloudVolumeFootprint = max(pixelFootprint, segmentLength);
    const float cloudWeatherFootprint = max(pixelFootprint, segmentLength * length(direction.xz));
    const float cloudDepth = integrateClouds ? cloudDensity(samplePoint, height, cloudVolumeFootprint, cloudWeatherFootprint) * _cloudExtinction * segmentLength : 0.0f;
    const float3 opticalDepth = atmosphereOpticalExtinction(segmentDensity) + cloudDepth;

    // 현재 높이의 시선 방향 투과율
    result.transmittance = exp(-opticalDepth);

    const float sunLength = raySphere(_planetCentre, _atmosphereRadius, samplePoint, sunDir).y;
    if (sunLength <= 0.0f) 
        return result;

    const float sunRadialProjection = atmosphereRadialProjection(samplePoint, sunDir, height);
    const AtmosphereOpticalDepth sunOpticalDepth = atmosphereSunOpticalDepth(height, sunRadialProjection, sunLength, allowReference);
    result.limitReached = sunOpticalDepth.limitReached;

#if ATMOSPHERE_PREVIEW_PASS
    const float sunVisibility = _previewAtmosphereShadows != 0u ? evaluateSurfaceSunVisibility(samplePoint, false) : 1.0f;
#else
    const float sunVisibility = evaluateSurfaceSunVisibility(samplePoint, false);
#endif
    // 구간의 평균 투과율은 광학 깊이가 작을 때 급수로 근사해 정밀도 손실을 줄인다.
    const float3 regularWeight = (1.0f - exp(-opticalDepth)) / max(opticalDepth, 1e-30f);
    const float3 seriesWeight = 1.0f - 0.5f * opticalDepth + opticalDepth * opticalDepth / 6.0f;
    const float3 intervalWeight = float3(opticalDepth.x < 1e-3f ? seriesWeight.x : regularWeight.x, opticalDepth.y < 1e-3f ? seriesWeight.y : regularWeight.y, opticalDepth.z < 1e-3f ? seriesWeight.z : regularWeight.z);
    const float3 sunIrradiance = atmosphereSunIrradiance() * sunVisibility * exp(-atmosphereOpticalExtinction(sunOpticalDepth.value));
    float cloudSunTransmittance = 1.0f;
    const float cloudScatteringDepth = cloudDepth * _cloudScatteringAlbedo;
    if (cloudDepth > 0.0f && sunVisibility > 0.0f)
    {
        const float2 planetHit = raySphere(_planetCentre, _densityReferenceRadius, samplePoint, sunDir);
        if (planetHit.y > 0.0f && planetHit.x < sunLength)
        {
            cloudSunTransmittance = 0.0f;
        }
        else
        {
            const float cloudSunDepth = cloudSunOpticalDepth(samplePoint, sunDir, sunLength, cloudVolumeFootprint, cloudWeatherFootprint);
            cloudSunTransmittance = exp(-cloudSunDepth);
            const float mu = clamp(dot(direction, sunDir), -1.0f, 1.0f);
            // 가중치가 낮고 넓은 위상 함수와 완화된 소광으로 고차 산란을 근사한다.
            const float singleScattering = cloudPhase(mu, 0.8f) * cloudSunTransmittance;
            const float multipleScattering = 0.35f * cloudPhase(mu, 0.35f) * exp(-0.35f * cloudSunDepth);
            result.inScattering = intervalWeight * sunIrradiance * cloudScatteringDepth * (singleScattering + multipleScattering);
        }
    }

    const float3 betaR = atmosphereRayleighScattering();
    const float3 betaM = atmosphereMieExtinction();
    const float3 betaMScattering = atmosphereMieScattering();
    result.inScattering += intervalWeight * sunIrradiance * cloudSunTransmittance * (betaR * phaseR * segmentDensity.x + betaMScattering * phaseM * segmentDensity.y);

    // 대기에서 이미 산란된 빛이 모든 방향에서 균일하게 들어온다고 근사한다.
    const float3 multipleIncident = atmosphereMultipleIncident(height, sunRadialProjection);
    result.inScattering += intervalWeight * multipleIncident * (betaR * segmentDensity.x + betaMScattering * segmentDensity.y + cloudScatteringDepth);

    // 지표에서 한 번 반사된 빛이 모든 방향에서 균일하게 들어온다고 근사한다.
    const float3 surfaceIncident = atmosphereSurfaceBounce(samplePoint);
    result.inScattering += intervalWeight * surfaceIncident * (betaR * segmentDensity.x + betaMScattering * segmentDensity.y + cloudScatteringDepth) / (4.0f * PI);
    return result;
}

#if ATMOSPHERE_PREVIEW_PASS
AtmosphereSegment calculateAtmospherePreview(float3 rayOrigin, float3 rayDir, float rayLength, float3 sunDir)
{
    AtmosphereSegment result = atmosphereIdentity();
    if (rayLength <= 0.0f)
        return result;

    const float mu = clamp(dot(rayDir, sunDir), -1.0f, 1.0f);
    const float phaseR = atmosphereRayleighPhase(mu);
    const float phaseM = atmosphereMiePhase(mu);
    const float inverseIntervalCount = rcp(float(_previewViewIntervalCount));
    float start = 0.0f;

    [loop]
    for (uint index = 0u; index < _previewViewIntervalCount; ++index)
    {
        const float u = float(index + 1u) * inverseIntervalCount;
        const float uSquared = u * u;   // 광학적으로 두꺼운 긴 경로에서는 카메라 가까이에 고정된 수의 구간을 더 촘촘히 배치한다.
        const float end = index + 1u == _previewViewIntervalCount ? rayLength : rayLength * uSquared * uSquared;
        result = composeAtmosphereIntervals(result, evaluateAtmosphereInterval(rayOrigin, rayDir, start, end, sunDir, phaseR, phaseM, false));
        if (all(result.transmittance < 1e-6f))
            break;

        start = end;
    }

    return result;
}
#else
AtmosphereSegment calculateAtmosphere(float3 rayOrigin, float3 rayDir, float rayLength, float3 sunDir, bool allowReference = true)
{
    AtmosphereSegment result = atmosphereIdentity();
    if (rayLength <= 0.0f) 
        return result;

    const float mu = clamp(dot(rayDir, sunDir), -1.0f, 1.0f);
    const float phaseR = atmosphereRayleighPhase(mu);
    const float phaseM = atmosphereMiePhase(mu);
    const uint requestedSeeds = clamp(_numInScatteringPoints, 1u, 128u);
    // 기준 모드의 직접 적분은 초기 구간을 더 촘촘히 배치한다. 일반 모드는 오차를 보고 구간을 나눈다.
    const uint seeds = atmosphereUsesLut(allowReference) ? requestedSeeds : max(requestedSeeds, 32u);
    const float height = atmosphereHeight(rayOrigin);
    const float radialDot = atmosphereRadialProjection(rayOrigin, rayDir, height);

    // 처리 대기 중인 구간과 아직 시작하지 않은 초기 구간까지 포함한 전체 작업 예산이다.
    const uint nodeBudget = clamp(_viewNodeBudget, 128u, 256u);
    uint visitedNodes = 0u;
    float3 stack[12];
    AtmosphereSegment estimateStack[12];
    [loop]
    for (uint seed = 0u; seed < seeds; ++seed)
    {
        uint size = 1u;
        // 초기 구간 경계를 제곱으로 배치해 긴 경로의 가까운 부분을 같은 예산으로 더 촘촘히 계산한다.
        const float u0 = float(seed) / seeds;
        const float u1 = float(seed + 1u) / seeds;
        stack[0] = float3(rayLength * u0 * u0, rayLength * u1 * u1, 0.0f);
        estimateStack[0] = evaluateAtmosphereInterval(rayOrigin, rayDir, stack[0].x, stack[0].y, sunDir, phaseR, phaseM, allowReference);

        [loop]
        while (size > 0u)
        {
            ++visitedNodes;

            const float3 node = stack[--size];
            const float start = node.x;
            const float end = node.y;
            const float midpoint = 0.5f * (start + end);
            const uint depth = uint(node.z);
            const float geometrySplit = atmosphereSplitPoint(height, radialDot, start, end);
            const float split = geometrySplit >= 0.0f ? geometrySplit : midpoint;
            // 상위 구간에서 두 부분으로 나눠 적분할 때 현재 구간을 이미 평가했다.
            const AtmosphereSegment coarse = estimateStack[size];
            const AtmosphereSegment left = evaluateAtmosphereInterval(rayOrigin, rayDir, start, split, sunDir, phaseR, phaseM, allowReference);
            const AtmosphereSegment right = evaluateAtmosphereInterval(rayOrigin, rayDir, split, end, sunDir, phaseR, phaseM, allowReference);
            const AtmosphereSegment fine = composeAtmosphereIntervals(left, right);

            const float fraction = (end - start) / rayLength;
            const bool transmittanceError = any(abs(fine.transmittance - coarse.transmittance) > 1e-5f * fraction + _integrationRelativeTolerance * abs(fine.transmittance));
            const bool radianceError = any(abs(fine.inScattering - coarse.inScattering) > 1e-5f * max(_sunIrradiance, 1.0f) * fraction + _integrationRelativeTolerance * abs(fine.inScattering));
            // 광학적으로 두꺼운 구간은 중점으로 구한 두 추정값이 모두 0에 가까워도
            // 구간 시작점 근처의 산란광을 놓칠 수 있으므로 더 잘게 나눈다.
            const bool opticallyThick = any(coarse.transmittance < 0.60653066f); // exp(-0.5)
            const bool needsSplit = geometrySplit >= 0.0f || transmittanceError || radianceError || opticallyThick;
            if (needsSplit && depth < _integrationMaxDepth && split > start && split < end && visitedNodes + size + (seeds - seed - 1u) + 2u <= nodeBudget)
            {
                estimateStack[size] = right;
                stack[size++] = float3(split, end, depth + 1u);
                estimateStack[size] = left;
                stack[size++] = float3(start, split, depth + 1u);
            }
            else
            {
                result = composeAtmosphereIntervals(result, fine);
                result.limitReached |= needsSplit ? 1u : 0u;
                result.workNodes = visitedNodes;
                // 누적 투과율이 백만분의 일 미만이면 남은 경로의 적분을 생략한다.
                // 배경 합성에는 이때까지 누적한 투과율을 사용한다.
                if (all(result.transmittance < 1e-6f))
                    return result;
            }
        }
    }
    
    return result;
}

AtmosphereSegment calculateCloudInterval(float3 rayOrigin, float3 rayDir, float start, float end, float3 sunDir, float pixelSampleOffset, out float resolveWeight)
{
    AtmosphereSegment result = atmosphereIdentity();
    resolveWeight = 0.0f;
    const float mu = clamp(dot(rayDir, sunDir), -1.0f, 1.0f);
    const float phaseR = atmosphereRayleighPhase(mu);
    const float phaseM = atmosphereMiePhase(mu);
    static const uint maxStepCount = 96u;
    // 잘 보이는 구름 구간의 샘플 간격을 유지하기 위해 전체 스텝 예산의 절반을 배정한다.
    static const uint regularStepCount = maxStepCount / 2u;
    static const uint farStepCount = maxStepCount - regularStepCount;
    static const float stepsPerShapePeriod = 64.0f;
    // 가장 세밀한 Worley 노이즈의 셀 하나당 샘플 두 개를 배치한다.
    static const float stepsPerDetailPeriod = 2.0f * DK_CLOUD_HIGH_FREQUENCY_CELL_COUNT;
    const float regularStepLength = _cloudShapePeriod / stepsPerShapePeriod;
    const float nearStepLength = min(_cloudDetailPeriod / stepsPerDetailPeriod, regularStepLength);
    const float shapeCellLength = _cloudShapePeriod / DK_CLOUD_LOW_FREQUENCY_CELL_COUNT;
    const float originDistance = length(rayOrigin);

    float stepStart = start;
    float farStepLengthIncrement = 0.0f;
    [loop]
    for (uint stepIndex = 0; stepIndex < maxStepCount && stepStart < end; ++stepIndex)
    {
        if (stepIndex == regularStepCount)
        {
            // 기본 간격으로 덮고 남는 거리만 뒤쪽 스텝에 등차수열로 분배한다.
            const float excessLength = max(0.0f, end - stepStart - farStepCount * regularStepLength);
            farStepLengthIncrement = (2.0f * excessLength) / float(farStepCount * (farStepCount - 1u));
        }

        const float regularWeight = saturate(stepStart / _cloudDetailPeriod);
        const float farStepLength = regularStepLength + (float(stepIndex) - float(regularStepCount)) * farStepLengthIncrement;
        const float stepLength = stepIndex < regularStepCount ? lerp(nearStepLength, regularStepLength, regularWeight) : farStepLength;
        // 구간 끝을 넘지 않게 자르고, 예산을 모두 쓰면 반올림으로 남은 거리까지 마지막 스텝에 포함한다.
        const float stepEnd = stepIndex + 1u == maxStepCount ? end : min(stepStart + stepLength, end);
        // 먼 샘플의 위치를 조금씩 옮겨 이웃 광선들이 같은 평면에서 반복 샘플링하지 않도록 한다.
        const float cameraDistance = originDistance + 0.5f * (stepStart + stepEnd);
        resolveWeight = smoothstep(0.5f * shapeCellLength, shapeCellLength, cameraDistance);
        const float sampleOffset = pixelSampleOffset * resolveWeight;
        result = composeAtmosphereIntervals(result, evaluateAtmosphereInterval(rayOrigin, rayDir, stepStart, stepEnd, sunDir, phaseR, phaseM, false, true, sampleOffset));
        if (all(result.transmittance < 1e-6f))
            break;

        stepStart = stepEnd;
    }
    return result;
}

AtmosphereSegment calculateAtmosphereWithClouds(float3 atmosphereStart, float3 rayDir, float rayLength, float3 sunDir, bool referencePixel, float pixelSampleOffset, out float resolveWeight)
{
    resolveWeight = 0.0f;
    // 맑은 대기 적분과 결과를 비교할 수 있도록 기준 모드와 진단 모드에서는 구름을 적분하지 않는다.
    float4 cloudIntervals = 0.0f;
    if (_cloudCoverage > 0.0f && _atmosphereSamplingMode == ATMOSPHERE_PRODUCTION && rayLength > 0.0f)
    {
        const float2 planetHit = raySphere(_planetCentre, _densityReferenceRadius, atmosphereStart, rayDir);
        const bool entersPlanet = planetHit.y > 0.0f && (planetHit.x > 0.0f || dot(atmosphereStart - _planetCentre, rayDir) < 0.0f);
        const float cloudRayEnd = entersPlanet ? min(planetHit.x, rayLength) : rayLength;
        cloudIntervals = cloudRayIntervals(atmosphereStart, rayDir, cloudRayEnd);
    }

    AtmosphereSegment result = atmosphereIdentity();
    float clearStart = 0.0f;
    const float2 nearCloudInterval = cloudIntervals.xy;
    if (nearCloudInterval.y > nearCloudInterval.x)
    {
        const AtmosphereSegment nearClear = calculateAtmosphere(atmosphereStart, rayDir, nearCloudInterval.x, sunDir, referencePixel);
        result = composeAtmosphereIntervals(result, nearClear);
        if (all(result.transmittance < 1e-6f))
            return result;

        float nearCloudResolveWeight;
        const AtmosphereSegment nearCloud = calculateCloudInterval(atmosphereStart, rayDir, nearCloudInterval.x, nearCloudInterval.y, sunDir, pixelSampleOffset, nearCloudResolveWeight);
        result = composeAtmosphereIntervals(result, nearCloud);
        resolveWeight = max(resolveWeight, nearCloudResolveWeight);
        if (all(result.transmittance < 1e-6f))
            return result;

        clearStart = nearCloudInterval.y;
    }

    const float2 farCloudInterval = cloudIntervals.zw;
    if (farCloudInterval.y > farCloudInterval.x)
    {
        const AtmosphereSegment middleClear = calculateAtmosphere(atmosphereStart + rayDir * clearStart, rayDir, farCloudInterval.x - clearStart, sunDir, referencePixel);
        result = composeAtmosphereIntervals(result, middleClear);
        if (all(result.transmittance < 1e-6f))
            return result;

        float farCloudResolveWeight;
        const AtmosphereSegment farCloud = calculateCloudInterval(atmosphereStart, rayDir, farCloudInterval.x, farCloudInterval.y, sunDir, pixelSampleOffset, farCloudResolveWeight);
        result = composeAtmosphereIntervals(result, farCloud);
        resolveWeight = max(resolveWeight, farCloudResolveWeight);
        if (all(result.transmittance < 1e-6f))
            return result;

        clearStart = farCloudInterval.y;
    }

    const AtmosphereSegment farClear = calculateAtmosphere(atmosphereStart + rayDir * clearStart, rayDir, rayLength - clearStart, sunDir, referencePixel);
    return composeAtmosphereIntervals(result, farClear);
}
#endif

float4 PSMain(VS_OUTPUT input) : SV_TARGET
{
    const float nearPlaneHalfHeightWS = _nearDistance * getFOVTangent();
    const float nearPlaneHalfWidthWS = nearPlaneHalfHeightWS * ((float)_resolution.x / (float)_resolution.y);
    const float2 nearPlaneUV = float2(input.uv.x, 1 - input.uv.y) * 2 - 1;
    const float3 rayDirToNearPlaneWS = getViewForwardDirection() * _nearDistance +  getViewRightDirection() * nearPlaneHalfWidthWS * nearPlaneUV.x +  getViewUpDirection() * nearPlaneHalfHeightWS * nearPlaneUV.y;

    // 카메라 상대좌표로 계산하기 때문에 origin은 0임
    const float3 rayOrigin = float3(0, 0, 0);
    const float3 rayDir = normalize(rayDirToNearPlaneWS);

    const Texture2D<float4> renderTexture = getTexture(_lightingIndex);
    const Texture2D<float4> depthTexture = getTexture(_sceneDepthIndex);
    const float4 originalCol = renderTexture.Load(uint3(input.uv * _resolution, 0));
    // 디버그 도형은 비조명 채널을 사용하며 대기 합성을 건너뛰어 원래 색을 보존한다.
    if (getTexture(_materialIndex).Load(uint3(input.uv * _resolution, 0)).z > 0.5f)
        return float4(originalCol.rgb, 0);

    const float3 sunDir = atmosphereSunDirection();
    // 작은 태양 원반 주변에서는 acos(dot) 대신 atan2를 사용해 각도 계산의 정밀도를 유지한다.
    const float sunAngle = atan2(length(cross(rayDir, sunDir)), dot(rayDir, sunDir));
    const float pixelAngle = max(fwidth(sunAngle), 1e-6f);
    const float sunAngularRadius = radians(_sunAngularRadius);
    const float sunCoverage = 1.0f - smoothstep(sunAngularRadius - pixelAngle * 0.5f, sunAngularRadius + pixelAngle * 0.5f, sunAngle);
    // 휘도가 균일한 원반을 정면으로 보는 면의 조사량은 L * pi * sin(radius)^2이다.
    const float sinRadius = sin(sunAngularRadius);
    const float3 sunRadiance = atmosphereSunIrradiance() * _sunRadianceScale / max(PI * sinRadius * sinRadius, 1e-8f);
    
    const float depth = depthTexture.Load(uint3(input.uv * _resolution, 0)).x;
    // 무한 원거리 평면을 쓰는 역방향 Z에는 near/viewZ가 저장되며, 깊이 0은 하늘이다.
    // 하늘은 깊이를 복원하지 않아 0으로 나누지 않도록 한다.
    const bool hasGeometry = depth > 0.0f;
    const float viewZ = hasGeometry ? _cameraProjectionMatrix._43 / (depth - _cameraProjectionMatrix._33) : 0.0f;
    // 카메라 위치로부터의 z위치를 카메라 위치로부터 길이로 변환
    const float linearDepthDistance = viewZ / max(dot(rayDir, getViewForwardDirection()), 1e-6f);

    const float2 hitInfo = raySphere(_planetCentre, _atmosphereRadius, rayOrigin, rayDir);
    const float destToAtmosphere = hitInfo.x;   // 대기 진입점까지의 거리. 카메라가 대기 안에 있으면 0이다.
    const float lengthAtmosphere = hitInfo.y;   // 대기 안을 지나는 길이. 카메라가 대기 안에 있으면 출구까지의 거리다.

    float3 backgroundRadiance = hasGeometry ? originalCol.rgb : /*float3(1, 1, 1) * */sunRadiance * sunCoverage;

    // 우주공간
    if(lengthAtmosphere == 0)
        return float4(backgroundRadiance, 0);

    const float atmosphereEnd = destToAtmosphere + lengthAtmosphere;
    const float rayEnd = hasGeometry ? min(linearDepthDistance, atmosphereEnd) : atmosphereEnd;
    const float integrationLength = max(0.0f, rayEnd - destToAtmosphere);
    const float3 atmosphereStart = rayOrigin + rayDir * destToAtmosphere;

    float cloudResolveWeight = 0.0f;
#if ATMOSPHERE_PREVIEW_PASS
    const AtmosphereSegment atmosphere = calculateAtmospherePreview(atmosphereStart, rayDir, integrationLength, sunDir);
#else
    // 중첩 직접 적분은 화면 중앙의 16×16 픽셀에서만 허용한다. 나머지 픽셀은 LUT를 사용한다.
    const bool referencePixel = all(abs(input.position.xy - 0.5f * float2(_resolution)) < 8.0f);
    const bool resolveClouds = hasGeometry == false && sunCoverage <= 0.0f;
    const int2 pixel = int2(input.position.xy);
    // 2×2 픽셀마다 서로 다른 네 샘플 위치를 사용한다. 블록별 시작 오프셋을 해시하고 프레임이 바뀌어도 유지한다.
    const uint sampleStratum = 2u * uint((pixel.x ^ pixel.y) & 1) + uint(pixel.y & 1);
    const float blockPhase = float(HashGridCell(pixel >> 1) >> 8u) * (1.0f / 16777216.0f);
    const float pixelSampleOffset = resolveClouds ? 0.25f * (sampleStratum + blockPhase) - 0.5f : 0.0f;
    float resolveWeight;
    const AtmosphereSegment atmosphere = calculateAtmosphereWithClouds(atmosphereStart, rayDir, integrationLength, sunDir, referencePixel, pixelSampleOffset, resolveWeight);
    cloudResolveWeight = resolveClouds ? resolveWeight : 0.0f;

    if (_atmosphereSamplingMode == ATMOSPHERE_LIMIT_DEBUG && referencePixel)
        return float4(atmosphere.limitReached != 0u ? float3(1, 0, 0) : float3(0, 0.25f, 0), 0);
    if (_atmosphereSamplingMode == ATMOSPHERE_WORK_DEBUG)
    {
        const float work = float(atmosphere.workNodes) / clamp(float(_viewNodeBudget), 128.0f, 256.0f);
        return float4(work, atmosphere.limitReached != 0u ? 0.0f : 0.25f, 1.0f - work, 0);
    }
    if (_atmosphereSamplingMode == ATMOSPHERE_TRANSMITTANCE_DEBUG)
        return float4(atmosphere.transmittance, 0);
#endif

    const float3 composedHDR = backgroundRadiance * atmosphere.transmittance + atmosphere.inScattering;
    // 알파에 저장한 구름의 공간 필터 가중치를 블룸을 거쳐 최종 출력 패스로 전달한다.
    return float4(composedHDR, cloudResolveWeight);
}
#endif
