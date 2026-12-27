#ifndef __DEFINE_ATMOSPHERE_HLSL__
#define __DEFINE_ATMOSPHERE_HLSL__

#include "Atmosphere/AtmosphereIntegration.hlsl"
#include "Atmosphere/AtmosphereGroundFog.hlsl"

cbuffer AtmosphereInputConstants : register(b2)
{
    uint _materialIndex;
    uint _lightingIndex;
    uint _sceneDepthIndex;
    uint _cloudSkyRadianceIndex;        // 시간 누적한 구름 하늘의 산란광. _cloudTemporalEnabled일 때만 읽는다.
    uint _cloudSkyTransmittanceIndex;   // 시간 누적한 구름 하늘의 투과율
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

float4 PSMain(VS_OUTPUT input) : SV_TARGET
{
    // 카메라 상대좌표로 계산하기 때문에 origin은 0임
    const float3 rayOrigin = float3(0, 0, 0);
    const float3 rayDir = atmosphereViewRayDirection(input.uv);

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

    // 하늘 픽셀은 절반 해상도로 시간 누적한 결과를 읽는다. 지오메트리가 있는 픽셀은 적분 거리가 픽셀마다 달라 직접 적분한다.
    if (hasGeometry == false && _cloudTemporalEnabled != 0u)
    {
        const float2 skyUV = clampCloudSkyUV(input.uv);
        const float3 skyTransmittance = getTexture(_cloudSkyTransmittanceIndex).SampleLevel(bilinearRepeatSampler, skyUV, 0.0f).rgb;
        const float3 skyRadiance = getTexture(_cloudSkyRadianceIndex).SampleLevel(bilinearRepeatSampler, skyUV, 0.0f).rgb;
        return float4(composeGroundFog(backgroundRadiance * skyTransmittance + skyRadiance, rayDir, GROUND_FOG_MAXIMUM_DISTANCE, input.position.xy), 1.0f);
    }

    const float atmosphereEnd = destToAtmosphere + lengthAtmosphere;
    const float rayEnd = hasGeometry ? min(linearDepthDistance, atmosphereEnd) : atmosphereEnd;
    const float integrationLength = max(0.0f, rayEnd - destToAtmosphere);
    const float3 atmosphereStart = rayOrigin + rayDir * destToAtmosphere;
    const float scatteringCosine = clamp(dot(rayDir, sunDir), -1.0f, 1.0f);
    const AtmosphereRay atmosphereRay = { atmosphereStart, rayDir, sunDir, scatteringCosine, atmosphereRayleighPhase(scatteringCosine), atmosphereMiePhase(scatteringCosine) };

    // 지터가 꺼져 있으면 0.5를 넘겨 스텝 경계를 그대로 둔다.
    const float cloudStepJitter = _cloudStepJitterEnabled != 0u ? interleavedGradientNoise(input.position.xy) : 0.5f;
    float cloudDistance;    // 시간 누적을 하지 않는 경로라 쓰지 않는다.
    const AtmosphereSegment atmosphere = calculateAtmosphereWithClouds(atmosphereRay, integrationLength, cloudStepJitter, cloudDistance);
    const float3 composedHDR = backgroundRadiance * atmosphere.transmittance + atmosphere.inScattering;
    return float4(composeGroundFog(composedHDR, rayDir, hasGeometry ? linearDepthDistance : GROUND_FOG_MAXIMUM_DISTANCE, input.position.xy), 1.0f);
}
#endif
