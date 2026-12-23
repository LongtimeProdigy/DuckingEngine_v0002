#include "Atmosphere/AtmosphereIntegration.hlsl"

cbuffer AtmosphereCloudSkyConstants : register(b2)
{
    uint _cloudSkyHistoryRadianceIndex;         // 이전 프레임 결과(읽기)
    uint _cloudSkyHistoryTransmittanceIndex;
    uint _cloudSkyRadianceUav;                  // 이번 프레임 결과(쓰기)
    uint _cloudSkyTransmittanceUav;
    uint _sceneDepthIndex;                      // 전체 해상도 씬 깊이(읽기)
};

// 건너뛴 텍셀만 섞인 이력을 걸러내는 유효 비율(alpha)의 하한. 작은 값으로 나눠 오차가 커지는 것을 막는다.
static const float kMinHistoryValidRatio = 1e-3f;
// 픽셀 범위를 정수로 바꿀 때 부동소수점 오차로 경계 픽셀이 빠지지 않게 넓히는 여유(픽셀 단위)
static const float kTexelFootprintMarginPixel = 0.01f;

// 이 텍셀을 bilinear로 읽는 전체 해상도 픽셀 중 하늘(depth == 0)이 하나라도 있는지 반환한다.
bool hasSkyPixelInTexelFootprint(uint2 texelIndex)
{
    const Texture2D<float4> depthTexture = getTexture(_sceneDepthIndex);
    const float2 pixelCountPerTexel = float2(_resolution) / float2(_cloudSkyResolution);
    // 픽셀 p는 텍셀 좌표 (p + 0.5) / pixelCountPerTexel - 0.5의 floor, floor + 1 텍셀을 읽는다. 이를 p에 대해 풀면 텍셀 t를 읽는 범위는 t - 1과 t + 1 위치 사이다.
    const float2 minPixelPosition = (float2(texelIndex) - 0.5f) * pixelCountPerTexel - 0.5f;
    const float2 maxPixelPosition = (float2(texelIndex) + 1.5f) * pixelCountPerTexel - 0.5f;
    const int2 minPixelIndex = max(int2(ceil(minPixelPosition - kTexelFootprintMarginPixel)), int2(0, 0));
    const int2 maxPixelIndex = min(int2(floor(maxPixelPosition + kTexelFootprintMarginPixel)), int2(_resolution) - 1);
    for (int y = minPixelIndex.y; y <= maxPixelIndex.y; ++y)
    {
        for (int x = minPixelIndex.x; x <= maxPixelIndex.x; ++x)
        {
            if (depthTexture.Load(int3(x, y, 0)).x == 0.0f)
                return true;
        }
    }
    return false;
}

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

    // 지형에 가려 어느 픽셀도 읽지 않는 텍셀은 적분하지 않는다. alpha 0은 유효한 이력이 아니라는 표시다.
    if (hasSkyPixelInTexelFootprint(id.xy) == false)
    {
        getTextureRW(_cloudSkyRadianceUav)[id.xy] = float4(0.0f, 0.0f, 0.0f, 0.0f);
        getTextureRW(_cloudSkyTransmittanceUav)[id.xy] = float4(0.0f, 0.0f, 0.0f, 0.0f);
        return;
    }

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
        const float2 historyUV = clampCloudSkyUV(previousUV);
        const float4 historyRadiance = getTexture(_cloudSkyHistoryRadianceIndex).SampleLevel(bilinearRepeatSampler, historyUV, 0.0f);
        const float4 historyTransmittance = getTexture(_cloudSkyHistoryTransmittanceIndex).SampleLevel(bilinearRepeatSampler, historyUV, 0.0f);
        // 건너뛴 텍셀은 rgb와 alpha가 모두 0이므로 rgb / alpha는 유효한 텍셀만의 가중 평균이다.
        if (historyRadiance.a > kMinHistoryValidRatio && historyTransmittance.a > kMinHistoryValidRatio)
        {
            radiance = lerp(radiance, historyRadiance.rgb / historyRadiance.a, _cloudHistoryWeight);
            transmittance = lerp(transmittance, historyTransmittance.rgb / historyTransmittance.a, _cloudHistoryWeight);
        }
    }

    getTextureRW(_cloudSkyRadianceUav)[id.xy] = float4(radiance, 1.0f);
    getTextureRW(_cloudSkyTransmittanceUav)[id.xy] = float4(transmittance, 1.0f);
}
