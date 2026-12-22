#include "Atmosphere/AtmosphereIntegration.hlsl"

cbuffer AtmosphereCloudSkyConstants : register(b2)
{
    uint _cloudSkyHistoryRadianceIndex;         // 이전 프레임 결과(읽기)
    uint _cloudSkyHistoryTransmittanceIndex;
    uint _cloudSkyRadianceUav;                  // 이번 프레임 결과(쓰기)
    uint _cloudSkyTransmittanceUav;
};

// 시선 방향이 이전 프레임 화면의 어느 uv였는지 구한다. 구름 하늘은 멀어서 카메라 이동은 무시하고 회전만 되짚으며, 화면 밖이면 false를 반환한다.
bool reprojectViewDirection(float3 direction, out float2 previousUV)
{
    previousUV = 0.0f;
    const float3 previousRight = _cloudPreviousCameraWorldMatrix._11_12_13;
    const float3 previousUp = _cloudPreviousCameraWorldMatrix._21_22_23;
    const float3 previousForward = _cloudPreviousCameraWorldMatrix._31_32_33;
    const float forwardComponent = dot(direction, previousForward);
    if (forwardComponent <= 1e-4f)
        return false;

    const float tangent = getFOVTangent();
    const float aspect = (float)_resolution.x / (float)_resolution.y;
    const float2 plane = float2(dot(direction, previousRight) / (tangent * aspect), dot(direction, previousUp) / tangent) / forwardComponent;
    previousUV = float2(plane.x * 0.5f + 0.5f, 0.5f - plane.y * 0.5f);
    return all(previousUV >= 0.0f) && all(previousUV <= 1.0f);
}

[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= _cloudSkyResolution.x || id.y >= _cloudSkyResolution.y)
        return;

    // 카메라 상대좌표로 계산하기 때문에 origin은 0이고, 하늘 픽셀이므로 지오메트리 없이 대기 끝까지 적분한다.
    const float3 rayOrigin = float3(0, 0, 0);
    const float2 uv = (float2(id.xy) + 0.5f) / float2(_cloudSkyResolution);
    const float3 rayDir = atmosphereViewRayDirection(uv);
    const float2 hitInfo = rayPlanetSphere(_atmosphereRadius, rayOrigin, rayDir);
    AtmosphereSegment sky = atmosphereIdentity();
    // 우주공간(hitInfo.y == 0)은 대기가 없어 투과율 1, 산란광 0으로 둔다.
    if (hitInfo.y > 0.0f)
    {
        const float3 sunDir = atmosphereSunDirection();
        const float scatteringCosine = clamp(dot(rayDir, sunDir), -1.0f, 1.0f);
        const float3 atmosphereStart = rayOrigin + rayDir * hitInfo.x;
        const AtmosphereRay atmosphereRay = { atmosphereStart, rayDir, sunDir, scatteringCosine, atmosphereRayleighPhase(scatteringCosine), atmosphereMiePhase(scatteringCosine) };

        // 프레임마다 황금비만큼 지터 값을 옮겨 누적하는 동안 [0, 1)을 고르게 훑는다. 256프레임마다 되감아 float 정밀도를 지킨다.
        const float pixelNoise = interleavedGradientNoise(float2(id.xy));
        const float cloudStepJitter = _cloudStepJitterEnabled != 0u ? frac(pixelNoise + 0.61803398875f * float(_cloudFrameCounter % 256u)) : 0.5f;
        sky = calculateAtmosphereWithClouds(atmosphereRay, hitInfo.y, cloudStepJitter);
    }

    float3 radiance = sky.inScattering;
    float3 transmittance = sky.transmittance;
    float2 previousUV;
    if (_cloudHistoryValid != 0u && reprojectViewDirection(rayDir, previousUV))
    {
        const float3 historyRadiance = getTexture(_cloudSkyHistoryRadianceIndex).SampleLevel(bilinearRepeatSampler, previousUV, 0.0f).rgb;
        const float3 historyTransmittance = getTexture(_cloudSkyHistoryTransmittanceIndex).SampleLevel(bilinearRepeatSampler, previousUV, 0.0f).rgb;
        radiance = lerp(radiance, historyRadiance, _cloudHistoryWeight);
        transmittance = lerp(transmittance, historyTransmittance, _cloudHistoryWeight);
    }

    getTextureRW(_cloudSkyRadianceUav)[id.xy] = float4(radiance, 1.0f);
    getTextureRW(_cloudSkyTransmittanceUav)[id.xy] = float4(transmittance, 1.0f);
}
