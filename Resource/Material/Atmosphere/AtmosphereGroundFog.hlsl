#ifndef __DEFINE_ATMOSPHERE_GROUND_FOG_HLSL__
#define __DEFINE_ATMOSPHERE_GROUND_FOG_HLSL__

#include "Atmosphere/AtmosphereIntegration.hlsl"
#include "Atmosphere/AtmosphereSkyLighting.hlsl"
#include "Canopy.hlsl"

// 안개를 적분하는 최대 거리(m). 이보다 먼 시선은 안개층 위로 벗어나거나 이미 안개에 묻힌 것으로 본다.
#define GROUND_FOG_MAXIMUM_DISTANCE 6000.0f
// 나무 그림자가 빛줄기로 보이는 가까운 구간의 길이(m)와 스텝 수. 수관의 틈보다 스텝이 길면 빛줄기가 끊긴다.
#define GROUND_FOG_SHAFT_DISTANCE 160.0f
#define GROUND_FOG_SHAFT_STEP_COUNT 64u
#define GROUND_FOG_FAR_STEP_COUNT 24u

// 월드 높이에서 안개의 소멸계수(1/m)를 반환한다.
float groundFogExtinction(float worldHeight)
{
    // 기준 높이 아래에서는 더 짙어지지 않게 해, 깊은 골짜기에서 값이 끝없이 커지는 것을 막는다.
    return _fogExtinction * exp(-max(worldHeight - _fogBaseWorldHeight, 0.0f) / _fogFalloffHeight);
}

// 카메라 앞의 안개를 적분해 배경 휘도에 안개의 투과율과 산란광을 합성한 휘도를 반환한다.
float3 composeGroundFog(float3 backgroundRadiance, float3 rayDirection, float rayLength, float2 pixelPosition)
{
    if (_fogExtinction <= 0.0f)
        return backgroundRadiance;

    const float3 sunDirection = atmosphereSunDirection();
    const float g = _fogAnisotropy;
    const float cosine = dot(rayDirection, sunDirection);
    const float phase = (1.0f - g * g) / (4.0f * PI * pow(max(1.0f + g * g - 2.0f * g * cosine, 1e-4f), 1.5f));
    const float3 sunRadiance = atmosphereSunIrradiance() * getSunTransmittance(float3(0.0f, 0.0f, 0.0f), sunDirection) * phase;
    // 위아래 반구의 하늘빛 평균을 안개에 고르게 들어오는 빛으로 쓴다.
    const float3 skyRadiance = 0.5f * (sampleSkyBand(_skyFilteredIndex, float3(0.0f, 1.0f, 0.0f), SKY_DIFFUSE_BAND) + sampleSkyBand(_skyFilteredIndex, float3(0.0f, -1.0f, 0.0f), SKY_DIFFUSE_BAND)) * _skyLightingStrength / PI;

    const float endDistance = min(rayLength, GROUND_FOG_MAXIMUM_DISTANCE);
    const float shaftEndDistance = min(endDistance, GROUND_FOG_SHAFT_DISTANCE);
    const float jitter = interleavedGradientNoise(pixelPosition);
    const uint stepCount = endDistance > shaftEndDistance ? GROUND_FOG_SHAFT_STEP_COUNT + GROUND_FOG_FAR_STEP_COUNT : GROUND_FOG_SHAFT_STEP_COUNT;
    float3 radiance = 0.0f;
    float transmittance = 1.0f;
    float stepStart = 0.0f;
    [loop]
    for (uint stepIndex = 0u; stepIndex < stepCount; ++stepIndex)
    {
        float stepEnd;
        if (stepIndex < GROUND_FOG_SHAFT_STEP_COUNT)
        {
            stepEnd = shaftEndDistance * float(stepIndex + 1u) / GROUND_FOG_SHAFT_STEP_COUNT;
        }
        else
        {
            const float ratio = float(stepIndex - GROUND_FOG_SHAFT_STEP_COUNT + 1u) / GROUND_FOG_FAR_STEP_COUNT;
            stepEnd = lerp(shaftEndDistance, endDistance, ratio * ratio);
        }
        const float stepLength = stepEnd - stepStart;
        const float3 samplePosition = rayDirection * (stepStart + stepLength * jitter);
        const float extinction = groundFogExtinction(getViewPosition().y + samplePosition.y);
        const float stepTransmittance = exp(-extinction * stepLength);
        const float sunVisibility = evaluateSurfaceSunVisibility(samplePosition, 0.0f, false);
        const float cloudTransmittance = sunVisibility > 0.0f && _cloudShadowEnabled != 0u ? sampleCloudSunTransmittance(samplePosition, atmosphereHeight(samplePosition), sunDirection) : 1.0f;
        // 숲속 안개는 수관에 가린 만큼 하늘빛을 덜 받는다. 먼 구간은 화면에서 작아 생략한다.
        const float canopyTransmittance = stepIndex < GROUND_FOG_SHAFT_STEP_COUNT ? evaluateCanopyZenithTransmittance(getViewPosition() + samplePosition) : 1.0f;
        radiance += transmittance * (1.0f - stepTransmittance) * (sunRadiance * sunVisibility * cloudTransmittance + skyRadiance * canopyTransmittance);
        transmittance *= stepTransmittance;
        stepStart = stepEnd;
    }
    return backgroundRadiance * transmittance + radiance;
}
#endif
