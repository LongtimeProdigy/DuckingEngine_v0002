#ifndef __DEFINE_ATMOSPHERE_INTEGRATION_HLSL__
#define __DEFINE_ATMOSPHERE_INTEGRATION_HLSL__

#include "CommonRendering.hlsl"
#include "CommonTexture.hlsl"
#include "Atmosphere/AtmosphereParameters.hlsl"
#include "Atmosphere/AtmosphereTransmittance.hlsl"
#include "Atmosphere/AtmosphereSurfaceBounce.hlsl"
#include "Atmosphere/AtmosphereMultipleScattering.hlsl"

#include "Atmosphere/AtmosphereClouds.hlsl"

struct AtmosphereSegment
{
    float3 transmittance;
    float3 inScattering;
    // 구름 그림자를 곱하지 않은 산란광. 맑은 대기 구간의 분할 판정에만 쓴다.
    float3 unshadowedInScattering;
    // 구간 안 구름의 광학 깊이. 시간 누적 재투영에 쓰는 구름 대표 거리의 가중치를 구한다.
    float cloudOpticalDepth;
};

struct AtmosphereRay
{
    float3 _origin;
    float3 _direction;
    float3 _sunDirection;
    float _scatteringCosine;
    float _rayleighPhase;
    float _miePhase;
};

AtmosphereSegment atmosphereIdentity()
{
    AtmosphereSegment result;
    result.transmittance = float3(1, 1, 1);
    result.inScattering = float3(0, 0, 0);
    result.unshadowedInScattering = float3(0, 0, 0);
    result.cloudOpticalDepth = 0.0f;
    return result;
}

AtmosphereSegment composeAtmosphereIntervals(AtmosphereSegment nearPart, AtmosphereSegment farPart)
{
    AtmosphereSegment result;
    result.transmittance = nearPart.transmittance * farPart.transmittance;
    result.inScattering = nearPart.inScattering + nearPart.transmittance * farPart.inScattering;    // 멀리있던 inScattering은 앞(near)의 transmittance에 영향을 받기떄문에 곱해야함
    result.unshadowedInScattering = nearPart.unshadowedInScattering + nearPart.transmittance * farPart.unshadowedInScattering;
    result.cloudOpticalDepth = nearPart.cloudOpticalDepth + farPart.cloudOpticalDepth;
    return result;
}

// 구간 중점의 밀도와 조명으로 구간 전체의 투과율과 카메라 방향 산란광을 근사한다.
AtmosphereSegment evaluateAtmosphereInterval(const AtmosphereRay ray, float2 interval, bool integrateClouds = false)
{
    AtmosphereSegment result = atmosphereIdentity();

    const float segmentLength = interval.y - interval.x;
    const float midpoint = 0.5f * (interval.x + interval.y);
    const float3 samplePoint = ray._origin + ray._direction * midpoint;
    const float heightAtDensity = atmosphereHeight(samplePoint);
    GPUASSERT(heightAtDensity <= (_atmosphereRadius - _densityReferenceRadius), float4(length(samplePoint), midpoint, 0, 0));

    const float4 segmentDensity = atmosphereDensity(heightAtDensity) * segmentLength;
    const float cloudDepth = integrateClouds ? cloudDensity(samplePoint, heightAtDensity) * _cloudExtinction * segmentLength : 0.0f;
    const float cloudScatteringDepth = cloudDepth * _cloudScatteringAlbedo;
    const float3 opticalDepth = atmosphereOpticalExtinction(segmentDensity) + cloudDepth;

    // 현재 높이의 시선 방향 투과율
    result.transmittance = exp(-opticalDepth);
    result.cloudOpticalDepth = cloudDepth;

    const float sunLength = rayPlanetSphere(_atmosphereRadius, samplePoint, ray._sunDirection).y;
    if (sunLength <= 0.0f) 
        return result;

    const float sunRadialProjection = atmosphereRadialProjection(samplePoint, ray._sunDirection, heightAtDensity);
    const float4 sunDensityColumns = atmosphereSunOpticalDepth(heightAtDensity, sunRadialProjection, sunLength);

    const float sunVisibility = evaluateSurfaceSunVisibility(samplePoint, 0.0f, false);
    const float3 meanTransmittance = atmosphereIntervalMeanTransmittance(opticalDepth, result.transmittance);
    const float3 sunIrradiance = atmosphereSunIrradiance() * sunVisibility * exp(-atmosphereOpticalExtinction(sunDensityColumns));
    float cloudSunTransmittance = 1.0f;
    if (_cloudShadowEnabled != 0u && any(sunIrradiance > 0.0f))
    {
        if (cloudDepth <= 0.0f)
        {
            cloudSunTransmittance = sampleCloudSunTransmittance(samplePoint, heightAtDensity, ray._sunDirection);
        }
        else
        {
            const float2 planetHit = rayPlanetSphere(_densityReferenceRadius, samplePoint, ray._sunDirection);
            if (planetHit.y > 0.0f && planetHit.x < sunLength)
            {
                cloudSunTransmittance = 0.0f;   //행성에 가려진 경우 어차피 samplePoint에 태양빛이 도달할 일이 없으니 투과율을 0으로 둔다.
            }
            else
            {
                cloudSunTransmittance = exp(-cloudSunOpticalDepth(samplePoint, ray._sunDirection, sunLength, cloudSunStepCount));
                result.inScattering = meanTransmittance * sunIrradiance * cloudScatteringDepth * cloudSunScatteringPhase(ray._scatteringCosine, cloudSunTransmittance);
            }
        }
    }

    // 태양 inScatterning 계산 (일반 대기 + 구름의 Tranmittance 모두 적용)
    const float3 betaR = atmosphereRayleighScattering();
    const float3 betaM = atmosphereMieScattering();
    const float3 atmosphereTransmittancedRGB = sunIrradiance * meanTransmittance * (betaR * ray._rayleighPhase * segmentDensity.x + betaM * ray._miePhase * segmentDensity.y);
    result.inScattering += atmosphereTransmittancedRGB * cloudSunTransmittance;

    // 대기에서 이미 산란된 빛이 모든 방향에서 균일하게 들어온다고 근사한다.
    const float3 multipleIncident = atmosphereMultipleIncident(heightAtDensity, sunRadialProjection);
    result.inScattering += meanTransmittance * multipleIncident * (betaR * segmentDensity.x + betaM * segmentDensity.y + cloudScatteringDepth);

    // 지표에서 한 번 반사된 빛이 모든 방향에서 균일하게 들어온다고 근사한다.
    const float3 surfaceIncident = atmosphereSurfaceBounce(samplePoint);
    result.inScattering += meanTransmittance * surfaceIncident * (betaR * segmentDensity.x + betaM * segmentDensity.y + cloudScatteringDepth) / (4.0f * PI);
    result.unshadowedInScattering = result.inScattering + atmosphereTransmittancedRGB * (1.0f - cloudSunTransmittance);
    return result;
}

// 맑은 대기 Interval의 여러 구간으로 나누어 최종 투과율 및 inScattering을 반환
AtmosphereSegment calculateAtmosphere(AtmosphereRay ray, float2 interval)
{
    AtmosphereSegment result = atmosphereIdentity();
    const float rayLength = interval.y - interval.x;
    if (rayLength <= 0.0f) 
        return result;

    ray._origin += ray._direction * interval.x;

#if ATMOSPHERE_LOW_QUALITY
    // 저사양에서 맑은 대기 구간당 중점 평가를 8회로 제한하고 시작점 부근에 샘플을 집중한다.
    const uint intervalCount = 8u;
    float start = 0.0f;
    [loop]
    for (uint index = 0u; index < intervalCount; ++index)
    {
        const float u = float(index + 1u) / intervalCount;
        const float uSquared = u * u;
        const float end = rayLength * uSquared * uSquared;
        result = composeAtmosphereIntervals(result, evaluateAtmosphereInterval(ray, float2(start, end)));
        if (all(result.transmittance < 1e-6f))
            return result;

        start = end;
    }
#else
    GPUASSERT(_numInScatteringPoints >= 1u && _numInScatteringPoints <= 128u);
    GPUASSERT(_viewNodeBudget >= 128u && _viewNodeBudget <= 256u);

    const uint seeds = _numInScatteringPoints;
    const float heightAtReference = atmosphereHeight(ray._origin);
    const float radialDot = atmosphereRadialProjection(ray._origin, ray._direction, heightAtReference);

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
        estimateStack[0] = evaluateAtmosphereInterval(ray, stack[0].xy);

        [loop]
        while (size > 0u)
        {
            ++visitedNodes;

            const float3 node = stack[--size];
            const float start = node.x;
            const float end = node.y;
            const float midpoint = 0.5f * (start + end);
            const uint depth = uint(node.z);
            const float geometrySplit = atmosphereSplitPoint(heightAtReference, radialDot, start, end);
            const float split = geometrySplit >= 0.0f ? geometrySplit : midpoint;
            // 상위 구간에서 두 부분으로 나눠 적분할 때 현재 구간을 이미 평가했다.
            const AtmosphereSegment coarse = estimateStack[size];
            const AtmosphereSegment left = evaluateAtmosphereInterval(ray, float2(start, split));
            const AtmosphereSegment right = evaluateAtmosphereInterval(ray, float2(split, end));
            const AtmosphereSegment fine = composeAtmosphereIntervals(left, right);

            const float fraction = (end - start) / rayLength;
            const bool transmittanceError = any(abs(fine.transmittance - coarse.transmittance) > 1e-5f * fraction + _integrationRelativeTolerance * abs(fine.transmittance));
            // 구름 그림자 경계는 불연속이라 나눠도 오차가 잘 줄지 않고 예산만 쓰므로, 판정에서는 그림자를 뺀 산란광을 비교한다.
            const bool radianceError = any(abs(fine.unshadowedInScattering - coarse.unshadowedInScattering) > 1e-5f * max(_sunIrradiance, 1.0f) * fraction + _integrationRelativeTolerance * abs(fine.unshadowedInScattering));
            // 광학적으로 두꺼운 구간은 중점으로 구한 두 추정값이 모두 0에 가까워도 구간 시작점 근처의 산란광을 놓칠 수 있으므로 더 잘게 나눈다.
            const bool opticallyThick = any(coarse.transmittance < 0.60653066f); // 0.60653066f == exp(-0.5)
            const bool needsSplit = geometrySplit >= 0.0f || transmittanceError || radianceError || opticallyThick;
            if (needsSplit && depth < _integrationMaxDepth && split > start && split < end && visitedNodes + size + (seeds - seed - 1u) + 2u <= _viewNodeBudget)
            {
                estimateStack[size] = right;
                stack[size++] = float3(split, end, depth + 1u);
                estimateStack[size] = left;
                stack[size++] = float3(start, split, depth + 1u);
            }
            else
            {
                result = composeAtmosphereIntervals(result, fine);
                // 누적 투과율이 백만분의 일 미만이면 남은 경로의 적분을 생략한다.
                if (all(result.transmittance < 1e-6f))
                    return result;
            }
        }
    }
#endif

    return result;
}
// 화면 픽셀 좌표마다 0~1 사이로 고르게 퍼지는 의사난수를 반환한다(Interleaved Gradient Noise).
float interleavedGradientNoise(float2 pixelPosition)
{
    return frac(52.9829189f * frac(dot(pixelPosition, float2(0.06711056f, 0.00583715f))));
}
// 시선이 구름층을 통과하는 구간 하나를 가변 간격으로 나눠, 가까운 쪽부터 대기와 구름의 산란광과 투과율을 누적한다. stepJitter(0~1)는 스텝 경계를 자기 스텝 길이만큼 흔드는 값이며 0.5면 흔들지 않는다.
// cloudDistanceSum과 layerDistanceSum은 (Σw·거리, Σw)이며 w는 각각 구름 불투명도와 전체 투과율 감소량이다. nearTransmittance는 이 구간 앞까지의 투과율이다.
AtmosphereSegment calculateCloudInterval(const AtmosphereRay ray, float2 interval, float stepJitter, float3 nearTransmittance, inout float2 cloudDistanceSum, inout float2 layerDistanceSum)
{
    static const uint maxStepCount = 96u;
    // 앞쪽 구간의 세부 형태가 뭉개지지 않도록 전체 스텝의 절반을 배정한다.
    static const uint nearStepCount = maxStepCount / 2u;
    static const uint farStepCount = maxStepCount - nearStepCount;

    static const float stepsPerShapePeriod = 64.0f;                                         // 큰 구름 형태를 만드는 노이즈 한 주기당 64스텝을 기준으로 삼습니다.
    static const float stepsPerDetailPeriod = 2.0f * DK_CLOUD_HIGH_FREQUENCY_CELL_COUNT;    // 세부 노이즈의 가장 작은 셀마다 두 번 샘플링합니다. 한 주기에 셀이 16개이므로 32스텝입니다.
    const float baseStepLength = _cloudShapePeriod / stepsPerShapePeriod;                   // 형태 노이즈 한 주기를 64로 나눠 기본 스텝 길이를 구함
    const float detailStepLength = min(_cloudDetailPeriod / stepsPerDetailPeriod, baseStepLength);  // 세부 노이즈 기준 길이와 기본 길이 중 짧은 값을 씀

    AtmosphereSegment result = atmosphereIdentity();
    const float intervalEndDistance = interval.y;
    float stepStartDistance = interval.x;   // origin으로부터의 거리
    float nominalStepStartDistance = interval.x;    // 지터를 적용하기 전의 스텝 시작 거리. 스텝 길이 규칙은 이 값으로 구한다.
    const float stepJitterOffset = stepJitter - 0.5f;   // -0.5~0.5. 경계를 앞뒤로 최대 반 스텝 옮긴다.
    float farStepLengthIncrement = 0.0f;    // 뒤쪽 스텝에서 간격을 한 칸마다 얼마나 늘릴지 저장

    [loop]
    for (uint stepIndex = 0u; stepIndex < maxStepCount && stepStartDistance < intervalEndDistance; ++stepIndex)
    {
        float stepLength;
        if (stepIndex < nearStepCount)  // 앞쪽 간격 규칙을 적용
        {
            const float baseStepWeight = saturate(nominalStepStartDistance / _cloudDetailPeriod);
            stepLength = lerp(detailStepLength, baseStepLength, baseStepWeight);
        }
        else
        {
            const uint farStepIndex = stepIndex - nearStepCount;
            if (farStepIndex == 0u)
            {
                // 기본 간격(baseStepLength)*farStepCount으로도 거리가 부족하면 남는 거리를 뒤쪽 스텝에 등차수열로 배분한다.
                const float remainingLength = intervalEndDistance - nominalStepStartDistance;
                const float excessLength = max(0.0f, remainingLength - farStepCount * baseStepLength);
                farStepLengthIncrement = (2.0f * excessLength) / float(farStepCount * (farStepCount - 1u));
            }
            stepLength = baseStepLength + float(farStepIndex) * farStepLengthIncrement;
        }

        // 스텝 경계를 자기 스텝 길이의 일부만큼 흔들어, 같은 고도각의 시선이 같은 높이를 샘플해 생기는 줄무늬를 픽셀마다 어긋나게 한다. 마지막 스텝에 반올림으로 남은 거리도 포함한다.
        const float nominalStepEndDistance = nominalStepStartDistance + stepLength;
        const float stepEndDistance = (stepIndex + 1u == maxStepCount) ? intervalEndDistance : min(nominalStepEndDistance + stepJitterOffset * stepLength, intervalEndDistance);
        const float2 stepInterval = float2(stepStartDistance, stepEndDistance);

        const AtmosphereSegment step = evaluateAtmosphereInterval(ray, stepInterval, true);
        const float3 transmittanceBeforeStep = result.transmittance;
        result = composeAtmosphereIntervals(result, step);
        const float stepMidDistance = 0.5f * (stepInterval.x + stepInterval.y);
        const float cloudWeight = dot(nearTransmittance * transmittanceBeforeStep, 1.0f / 3.0f) * (1.0f - exp(-step.cloudOpticalDepth));
        const float layerWeight = dot(nearTransmittance * (transmittanceBeforeStep - result.transmittance), 1.0f / 3.0f);
        cloudDistanceSum += float2(stepMidDistance, 1.0f) * cloudWeight;
        layerDistanceSum += float2(stepMidDistance, 1.0f) * layerWeight;
        if (all(result.transmittance < 1e-6f))
            break;

        nominalStepStartDistance = nominalStepEndDistance;
        stepStartDistance = stepEndDistance;
    }
    return result;
}

// 구름이 있는 시선은 구름 불투명도 가중 거리, 구름층의 맑은 곳만 지난 시선은 층 안 투과율 감소량 가중 거리, 층을 지나지 않은 시선은 rayLength를 반환한다.
float cloudRepresentativeDistance(float2 cloudDistanceSum, float2 layerDistanceSum, float rayLength)
{
    if (cloudDistanceSum.y > 0.0f)
        return cloudDistanceSum.x / cloudDistanceSum.y;
    if (layerDistanceSum.y > 0.0f)
        return layerDistanceSum.x / layerDistanceSum.y;
    return rayLength;
}

// 시선의 대기와 구름을 적분한 결과를 반환한다. cloudDistance는 시선 시작점에서 구름층의 대표 지점까지의 거리이며, 구름층을 지나지 않으면 rayLength다.
AtmosphereSegment calculateAtmosphereWithClouds(const AtmosphereRay ray, float rayLength, float cloudStepJitter, out float cloudDistance)
{
    cloudDistance = rayLength;
    float2 cloudDistanceSum = 0.0f;
    float2 layerDistanceSum = 0.0f;

    float4 cloudIntervals = 0.0f;
    if (_cloudEnabled != 0u && _cloudCoverage > 0.0f && rayLength > 0.0f)
    {
        const float2 planetHit = rayPlanetSphere(_densityReferenceRadius, ray._origin, ray._direction);
        const bool entersPlanet = planetHit.y > 0.0f && (planetHit.x > 0.0f || dot(ray._origin - _planetCentre, ray._direction) < 0.0f);
        const float cloudRayEnd = entersPlanet ? min(planetHit.x, rayLength) : rayLength;
        cloudIntervals = cloudRayIntervals(ray._origin, ray._direction, cloudRayEnd);
    }

    // 계산상 최악의 상황 : 바깥 대기1 -> 가까운 구름층 -> 안쪽 대기 -> 먼 구름층 -> 바깥 대기2 (구름층이 도넛 모양이라 행성 대기를 가로로 지르면 가능함)
    AtmosphereSegment result = atmosphereIdentity();
    float startOffset = 0.0f;
    const float2 nearCloudInterval = cloudIntervals.xy;
    if (nearCloudInterval.y > nearCloudInterval.x)
    {
        // 바깥 대기1
        const AtmosphereSegment nearClear = calculateAtmosphere(ray, float2(0.0f, nearCloudInterval.x));
        result = composeAtmosphereIntervals(result, nearClear);
        if (all(result.transmittance < 1e-6f))
            return result;

        // 가까운 구름층
        const AtmosphereSegment nearCloud = calculateCloudInterval(ray, nearCloudInterval, cloudStepJitter, result.transmittance, cloudDistanceSum, layerDistanceSum);
        result = composeAtmosphereIntervals(result, nearCloud);
        cloudDistance = cloudRepresentativeDistance(cloudDistanceSum, layerDistanceSum, rayLength);
        if (all(result.transmittance < 1e-6f))
            return result;

        startOffset = nearCloudInterval.y;
    }

    const float2 farCloudInterval = cloudIntervals.zw;
    if (farCloudInterval.y > farCloudInterval.x)
    {
        // 바깥 대기1 or 안쪽 대기
        const AtmosphereSegment middleClear = calculateAtmosphere(ray, float2(startOffset, farCloudInterval.x));
        result = composeAtmosphereIntervals(result, middleClear);
        if (all(result.transmittance < 1e-6f))
            return result;

        // 가까운 구름층 or 먼 구름층
        const AtmosphereSegment farCloud = calculateCloudInterval(ray, farCloudInterval, cloudStepJitter, result.transmittance, cloudDistanceSum, layerDistanceSum);
        result = composeAtmosphereIntervals(result, farCloud);
        cloudDistance = cloudRepresentativeDistance(cloudDistanceSum, layerDistanceSum, rayLength);
        if (all(result.transmittance < 1e-6f))
            return result;

        startOffset = farCloudInterval.y;
    }

    // 바깥 대기1 or 바깥 대기1
    const AtmosphereSegment farClear = calculateAtmosphere(ray, float2(startOffset, rayLength));
    return composeAtmosphereIntervals(result, farClear);
}


// 화면 uv(왼쪽 위가 원점)에 해당하는 카메라 상대 시선의 단위 방향을 반환한다.
float3 atmosphereViewRayDirection(float2 uv)
{
    const float nearPlaneHalfHeightWS = _nearDistance * getFOVTangent();
    const float nearPlaneHalfWidthWS = nearPlaneHalfHeightWS * ((float)_resolution.x / (float)_resolution.y);
    const float2 nearPlaneUV = float2(uv.x, 1 - uv.y) * 2 - 1;
    const float3 rayDirToNearPlane = getViewForwardDirection() * _nearDistance +  getViewRightDirection() * nearPlaneHalfWidthWS * nearPlaneUV.x +  getViewUpDirection() * nearPlaneHalfHeightWS * nearPlaneUV.y;
    return normalize(rayDirToNearPlane);
}

// 구름 하늘 텍스처를 읽을 uv를 텍셀 중심 범위로 제한해 반환한다. repeat sampler가 화면 반대편 텍셀을 섞지 않게 한다.
float2 clampCloudSkyUV(float2 uv)
{
    const float2 halfTexelUV = 0.5f / float2(_cloudSkyResolution);
    return clamp(uv, halfTexelUV, 1.0f - halfTexelUV);
}

#endif
