#ifndef __DEFINE_ATMOSPHERE_HLSL__
#define __DEFINE_ATMOSPHERE_HLSL__

#if ATMOSPHERE_PREVIEW_PASS
#define ATMOSPHERE_FORCE_LUT
#endif

#include "CommonRendering.hlsl"
#include "CommonTexture.hlsl"
#include "Atmosphere/AtmosphereParameters.hlsl"
#include "Atmosphere/AtmosphereTransmittance.hlsl"
#include "Atmosphere/AtmosphereSurfaceBounce.hlsl"
#include "Atmosphere/AtmosphereMultipleScattering.hlsl"

#if ATMOSPHERE_PREVIEW_PASS == 0
#include "Atmosphere/AtmosphereClouds.hlsl"
#endif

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

struct AtmosphereRay
{
    float3 _origin;
    float3 _direction;
    float3 _sunDirection;
    float _scatteringCosine;
    float _rayleighPhase;
    float _miePhase;
};

static const uint ATMOSPHERE_INTERVAL_CLEAR = 0u;
static const uint ATMOSPHERE_INTERVAL_REFERENCE_ALLOWED = 1u;
static const uint ATMOSPHERE_INTERVAL_CLOUD = 2u;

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

float cloudPhase(float mu, float anisotropy)
{
    const float denominator = 1.0f + anisotropy * anisotropy - 2.0f * anisotropy * mu;
    return (1.0f - anisotropy * anisotropy) / (4.0f * PI * denominator * sqrt(denominator));
}
// 구간 중점의 밀도와 조명으로 구간 전체의 투과율과 카메라 방향 산란광을 근사한다.
AtmosphereSegment evaluateAtmosphereInterval(const AtmosphereRay ray, float2 interval, uint intervalMode)
{
    AtmosphereSegment result = atmosphereIdentity();

    const float segmentLength = interval.y - interval.x;
    const float midpoint = 0.5f * (interval.x + interval.y);
    const float3 samplePoint = ray._origin + ray._direction * midpoint;
    const float heightAtDensity = atmosphereHeight(samplePoint);
    GPUASSERT(heightAtDensity <= (_atmosphereRadius - _densityReferenceRadius), float4(length(samplePoint), midpoint, 0, 0));

    const float4 segmentDensity = atmosphereDensity(heightAtDensity) * segmentLength;
#if ATMOSPHERE_PREVIEW_PASS == 0
    const bool integrateClouds = intervalMode == ATMOSPHERE_INTERVAL_CLOUD;
    const float cameraDistance = integrateClouds ? length(samplePoint) : 0.0f;
    const float pixelFootprint = 2.0f * getFOVTangent() * cameraDistance / float(_resolution.y);
    const float cloudVolumeFootprint = max(pixelFootprint, segmentLength);
    const float cloudWeatherFootprint = max(pixelFootprint, segmentLength * length(ray._direction.xz));
    const float cloudDepth = integrateClouds ? cloudDensity(samplePoint, heightAtDensity, cloudVolumeFootprint, cloudWeatherFootprint) * _cloudExtinction * segmentLength : 0.0f;
    const float cloudScatteringDepth = cloudDepth * _cloudScatteringAlbedo;
#else
    const float cloudDepth = 0.0f;
    const float cloudScatteringDepth = 0.0f;
#endif
    const float3 opticalDepth = atmosphereOpticalExtinction(segmentDensity) + cloudDepth;

    // 현재 높이의 시선 방향 투과율
    result.transmittance = exp(-opticalDepth);

    const float sunLength = rayPlanetSphere(_atmosphereRadius, samplePoint, ray._sunDirection).y;
    if (sunLength <= 0.0f) 
        return result;

    const float sunRadialProjection = atmosphereRadialProjection(samplePoint, ray._sunDirection, heightAtDensity);
    const bool allowReference = intervalMode == ATMOSPHERE_INTERVAL_REFERENCE_ALLOWED;
    const AtmosphereOpticalDepth sunOpticalDepth = atmosphereSunOpticalDepth(heightAtDensity, sunRadialProjection, sunLength, allowReference);
    result.limitReached = sunOpticalDepth.limitReached;

#if ATMOSPHERE_PREVIEW_PASS
    const float sunVisibility = _previewAtmosphereShadows != 0u ? evaluateSurfaceSunVisibility(samplePoint, false) : 1.0f;
#else
    const float sunVisibility = evaluateSurfaceSunVisibility(samplePoint, false);
#endif
    const float3 meanTransmittance = atmosphereIntervalMeanTransmittance(opticalDepth, result.transmittance);
    const float3 sunIrradiance = atmosphereSunIrradiance() * sunVisibility * exp(-atmosphereOpticalExtinction(sunOpticalDepth.value));
    float cloudSunTransmittance = 1.0f;
#if ATMOSPHERE_PREVIEW_PASS == 0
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
                cloudSunTransmittance = 0.0f;
            }
            else
            {
                const float cloudSunDepth = cloudSunOpticalDepth(samplePoint, ray._sunDirection, sunLength, cloudVolumeFootprint, cloudWeatherFootprint, cloudSunStepCount);
                cloudSunTransmittance = exp(-cloudSunDepth);
                // 가중치가 낮고 넓은 위상 함수와 완화된 소광으로 고차 산란을 근사한다.
                const float singleScattering = cloudPhase(ray._scatteringCosine, 0.8f) * cloudSunTransmittance;
                const float multipleScattering = 0.35f * cloudPhase(ray._scatteringCosine, 0.35f) * exp(-0.35f * cloudSunDepth);
                result.inScattering = meanTransmittance * sunIrradiance * cloudScatteringDepth * (singleScattering + multipleScattering);
            }
        }
    }
#endif

    // 태양 inScatterning 계산
    const float3 betaR = atmosphereRayleighScattering();
    const float3 betaM = atmosphereMieScattering();
    result.inScattering += meanTransmittance * sunIrradiance * cloudSunTransmittance * (betaR * ray._rayleighPhase * segmentDensity.x + betaM * ray._miePhase * segmentDensity.y);

    // 대기에서 이미 산란된 빛이 모든 방향에서 균일하게 들어온다고 근사한다.
    const float3 multipleIncident = atmosphereMultipleIncident(heightAtDensity, sunRadialProjection);
    result.inScattering += meanTransmittance * multipleIncident * (betaR * segmentDensity.x + betaM * segmentDensity.y + cloudScatteringDepth);

    // 지표에서 한 번 반사된 빛이 모든 방향에서 균일하게 들어온다고 근사한다.
    const float3 surfaceIncident = atmosphereSurfaceBounce(samplePoint);
    result.inScattering += meanTransmittance * surfaceIncident * (betaR * segmentDensity.x + betaM * segmentDensity.y + cloudScatteringDepth) / (4.0f * PI);
    return result;
}

#if ATMOSPHERE_PREVIEW_PASS
// 프리뷰에서 맑은 대기의 시선 방향 산란광과 투과율을 고정된 스텝 예산으로 적분한다.
AtmosphereSegment calculateAtmospherePreview(const AtmosphereRay ray, float rayLength)
{
    AtmosphereSegment result = atmosphereIdentity();
    if (rayLength <= 0.0f)
        return result;

    const float inverseIntervalCount = rcp(float(_previewViewIntervalCount));
    float start = 0.0f;

    [loop]
    for (uint index = 0u; index < _previewViewIntervalCount; ++index)
    {
        const float u = float(index + 1u) * inverseIntervalCount;
        const float uSquared = u * u;   // 광학적으로 두꺼운 긴 경로에서는 카메라 가까이에 고정된 수의 구간을 더 촘촘히 배치한다.
        const float end = index + 1u == _previewViewIntervalCount ? rayLength : rayLength * uSquared * uSquared;
        result = composeAtmosphereIntervals(result, evaluateAtmosphereInterval(ray, float2(start, end), ATMOSPHERE_INTERVAL_CLEAR));
        if (all(result.transmittance < 1e-6f))
            break;

        start = end;
    }

    return result;
}
#else
// 맑은 대기 Interval의 여러 구간으로 나누어 최종 투과율 및 inScattering을 반환
AtmosphereSegment calculateAtmosphere(AtmosphereRay ray, float2 interval, uint intervalMode)
{
    AtmosphereSegment result = atmosphereIdentity();
    const float rayLength = interval.y - interval.x;
    if (rayLength <= 0.0f) 
        return result;

    ray._origin += ray._direction * interval.x;

    GPUASSERT(_numInScatteringPoints >= 1u && _numInScatteringPoints <= 128u);
    GPUASSERT(_viewNodeBudget >= 128u && _viewNodeBudget <= 256u);

    const bool allowReference = intervalMode == ATMOSPHERE_INTERVAL_REFERENCE_ALLOWED;
    const uint seeds = atmosphereUsesLut(allowReference) ? _numInScatteringPoints : max(_numInScatteringPoints, 32u);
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
        estimateStack[0] = evaluateAtmosphereInterval(ray, stack[0].xy, intervalMode);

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
            const AtmosphereSegment left = evaluateAtmosphereInterval(ray, float2(start, split), intervalMode);
            const AtmosphereSegment right = evaluateAtmosphereInterval(ray, float2(split, end), intervalMode);
            const AtmosphereSegment fine = composeAtmosphereIntervals(left, right);

            const float fraction = (end - start) / rayLength;
            const bool transmittanceError = any(abs(fine.transmittance - coarse.transmittance) > 1e-5f * fraction + _integrationRelativeTolerance * abs(fine.transmittance));
            const bool radianceError = any(abs(fine.inScattering - coarse.inScattering) > 1e-5f * max(_sunIrradiance, 1.0f) * fraction + _integrationRelativeTolerance * abs(fine.inScattering));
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
                result.limitReached |= needsSplit ? 1u : 0u;
                result.workNodes = visitedNodes;
                // 누적 투과율이 백만분의 일 미만이면 남은 경로의 적분을 생략한다.
                if (all(result.transmittance < 1e-6f))
                    return result;
            }
        }
    }
    
    return result;
}
// 시선이 구름층을 통과하는 구간 하나를 가변 간격으로 나눠, 가까운 쪽부터 대기와 구름의 산란광과 투과율을 누적한다.
AtmosphereSegment calculateCloudInterval(const AtmosphereRay ray, float2 interval)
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
    float farStepLengthIncrement = 0.0f;    // 뒤쪽 스텝에서 간격을 한 칸마다 얼마나 늘릴지 저장

    [loop]
    for (uint stepIndex = 0u; stepIndex < maxStepCount && stepStartDistance < intervalEndDistance; ++stepIndex)
    {
        float stepLength;
        if (stepIndex < nearStepCount)  // 앞쪽 간격 규칙을 적용
        {
            const float baseStepWeight = saturate(stepStartDistance / _cloudDetailPeriod);
            stepLength = lerp(detailStepLength, baseStepLength, baseStepWeight);
        }
        else
        {
            const uint farStepIndex = stepIndex - nearStepCount;
            if (farStepIndex == 0u)
            {
                // 기본 간격(baseStepLength)*farStepCount으로도 거리가 부족하면 남는 거리를 뒤쪽 스텝에 등차수열로 배분한다.
                const float remainingLength = intervalEndDistance - stepStartDistance;
                const float excessLength = max(0.0f, remainingLength - farStepCount * baseStepLength);
                farStepLengthIncrement = (2.0f * excessLength) / float(farStepCount * (farStepCount - 1u));
            }
            stepLength = baseStepLength + float(farStepIndex) * farStepLengthIncrement;
        }

        // 마지막 스텝에 반올림으로 남은 거리도 포함한다.
        const float stepEndDistance = (stepIndex + 1u == maxStepCount) ? intervalEndDistance : min(stepStartDistance + stepLength, intervalEndDistance);
        const float2 stepInterval = float2(stepStartDistance, stepEndDistance);

        const AtmosphereSegment step = evaluateAtmosphereInterval(ray, stepInterval, ATMOSPHERE_INTERVAL_CLOUD);
        result = composeAtmosphereIntervals(result, step);
        if (all(result.transmittance < 1e-6f))
            break;

        stepStartDistance = stepEndDistance;
    }
    return result;
}

AtmosphereSegment calculateAtmosphereWithClouds(const AtmosphereRay ray, float rayLength, bool referencePixel)
{
    // 맑은 대기 적분과 결과를 비교할 수 있도록 기준 모드와 진단 모드에서는 구름을 적분하지 않는다.
    float4 cloudIntervals = 0.0f;
    if (_cloudCoverage > 0.0f && _atmosphereSamplingMode == ATMOSPHERE_PRODUCTION && rayLength > 0.0f)
    {
        const float2 planetHit = rayPlanetSphere(_densityReferenceRadius, ray._origin, ray._direction);
        const bool entersPlanet = planetHit.y > 0.0f && (planetHit.x > 0.0f || dot(ray._origin - _planetCentre, ray._direction) < 0.0f);
        const float cloudRayEnd = entersPlanet ? min(planetHit.x, rayLength) : rayLength;
        cloudIntervals = cloudRayIntervals(ray._origin, ray._direction, cloudRayEnd);
    }

    // 계산상 최악의 상황 : 바깥 대기1 -> 가까운 구름층 -> 안쪽 대기 -> 먼 구름층 -> 바깥 대기2 (구름층이 도넛 모양이라 행성 대기를 가로로 지르면 가능함)
    AtmosphereSegment result = atmosphereIdentity();
    const uint clearMode = referencePixel ? ATMOSPHERE_INTERVAL_REFERENCE_ALLOWED : ATMOSPHERE_INTERVAL_CLEAR;
    float startOffset = 0.0f;
    const float2 nearCloudInterval = cloudIntervals.xy;
    if (nearCloudInterval.y > nearCloudInterval.x)
    {
        // 바깥 대기1
        const AtmosphereSegment nearClear = calculateAtmosphere(ray, float2(0.0f, nearCloudInterval.x), clearMode);
        result = composeAtmosphereIntervals(result, nearClear);
        if (all(result.transmittance < 1e-6f))
            return result;

        // 가까운 구름층
        const AtmosphereSegment nearCloud = calculateCloudInterval(ray, nearCloudInterval);
        result = composeAtmosphereIntervals(result, nearCloud);
        if (all(result.transmittance < 1e-6f))
            return result;

        startOffset = nearCloudInterval.y;
    }

    const float2 farCloudInterval = cloudIntervals.zw;
    if (farCloudInterval.y > farCloudInterval.x)
    {
        const AtmosphereSegment middleClear = calculateAtmosphere(ray, float2(startOffset, farCloudInterval.x), clearMode);
        result = composeAtmosphereIntervals(result, middleClear);
        if (all(result.transmittance < 1e-6f))
            return result;

        const AtmosphereSegment farCloud = calculateCloudInterval(ray, farCloudInterval);
        result = composeAtmosphereIntervals(result, farCloud);
        if (all(result.transmittance < 1e-6f))
            return result;

        startOffset = farCloudInterval.y;
    }

    const AtmosphereSegment farClear = calculateAtmosphere(ray, float2(startOffset, rayLength), clearMode);
    return composeAtmosphereIntervals(result, farClear);
}
#endif

float4 PSMain(VS_OUTPUT input) : SV_TARGET
{
    const float nearPlaneHalfHeightWS = _nearDistance * getFOVTangent();
    const float nearPlaneHalfWidthWS = nearPlaneHalfHeightWS * ((float)_resolution.x / (float)_resolution.y);
    const float2 nearPlaneUV = float2(input.uv.x, 1 - input.uv.y) * 2 - 1;
    const float3 rayDirToNearPlane = getViewForwardDirection() * _nearDistance +  getViewRightDirection() * nearPlaneHalfWidthWS * nearPlaneUV.x +  getViewUpDirection() * nearPlaneHalfHeightWS * nearPlaneUV.y;

    // 카메라 상대좌표로 계산하기 때문에 origin은 0임
    const float3 rayOrigin = float3(0, 0, 0);
    const float3 rayDir = normalize(rayDirToNearPlane);

    const Texture2D<float4> renderTexture = getTexture(_lightingIndex);
    const Texture2D<float4> depthTexture = getTexture(_sceneDepthIndex);
    const float4 originalCol = renderTexture.Load(uint3(input.uv * _resolution, 0));
    // 디버그 도형은 비조명 채널을 사용하며 대기 합성을 건너뛰어 원래 색을 보존한다.
    if (getTexture(_materialIndex).Load(uint3(input.uv * _resolution, 0)).z > 0.5f)
        return float4(originalCol.rgb, 1.0f);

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

    const float2 hitInfo = rayPlanetSphere(_atmosphereRadius, rayOrigin, rayDir);
    const float destToAtmosphere = hitInfo.x;   // 대기 진입점까지의 거리. 카메라가 대기 안에 있으면 0이다.
    const float lengthAtmosphere = hitInfo.y;   // 대기 안을 지나는 길이. 카메라가 대기 안에 있으면 출구까지의 거리다.

    float3 backgroundRadiance = hasGeometry ? originalCol.rgb : /*float3(1, 1, 1) * */sunRadiance * sunCoverage;

    // 우주공간
    if(lengthAtmosphere == 0)
        return float4(backgroundRadiance, 1.0f);

    const float atmosphereEnd = destToAtmosphere + lengthAtmosphere;
    const float rayEnd = hasGeometry ? min(linearDepthDistance, atmosphereEnd) : atmosphereEnd;
    const float integrationLength = max(0.0f, rayEnd - destToAtmosphere);
    const float3 atmosphereStart = rayOrigin + rayDir * destToAtmosphere;
    const float scatteringCosine = clamp(dot(rayDir, sunDir), -1.0f, 1.0f);
    const AtmosphereRay atmosphereRay = { atmosphereStart, rayDir, sunDir, scatteringCosine, atmosphereRayleighPhase(scatteringCosine), atmosphereMiePhase(scatteringCosine) };

#if ATMOSPHERE_PREVIEW_PASS
    const AtmosphereSegment atmosphere = calculateAtmospherePreview(atmosphereRay, integrationLength);
#else
    // 중첩 직접 적분은 화면 중앙의 16×16 픽셀에서만 허용한다. 나머지 픽셀은 LUT를 사용한다.
    const bool referencePixel = all(abs(input.position.xy - 0.5f * float2(_resolution)) < 8.0f);
    const AtmosphereSegment atmosphere = calculateAtmosphereWithClouds(atmosphereRay, integrationLength, referencePixel);

    if (_atmosphereSamplingMode == ATMOSPHERE_LIMIT_DEBUG && referencePixel)
        return float4(atmosphere.limitReached != 0u ? float3(1, 0, 0) : float3(0, 0.25f, 0), 1.0f);
    if (_atmosphereSamplingMode == ATMOSPHERE_WORK_DEBUG)
    {
        const float work = float(atmosphere.workNodes) / clamp(float(_viewNodeBudget), 128.0f, 256.0f);
        return float4(work, atmosphere.limitReached != 0u ? 0.0f : 0.25f, 1.0f - work, 1.0f);
    }
    if (_atmosphereSamplingMode == ATMOSPHERE_TRANSMITTANCE_DEBUG)
        return float4(atmosphere.transmittance, 1.0f);
#endif

    const float3 composedHDR = backgroundRadiance * atmosphere.transmittance + atmosphere.inScattering;
    return float4(composedHDR, 1.0f);
}
#endif
