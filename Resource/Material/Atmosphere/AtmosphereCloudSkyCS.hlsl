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

// 이전 카메라 기준 상대 위치가 이전 프레임 화면의 어느 uv였는지 구하며, 화면 밖이면 false를 반환한다.
bool reprojectPreviousRelativePosition(float3 previousRelativePosition, out float2 previousUV)
{
    previousUV = 0.0f;
    const float3 previousRight = _cloudPreviousCameraWorldMatrix._11_12_13;
    const float3 previousUp = _cloudPreviousCameraWorldMatrix._21_22_23;
    const float3 previousForward = _cloudPreviousCameraWorldMatrix._31_32_33;
    const float forwardComponent = dot(previousRelativePosition, previousForward);
    if (forwardComponent <= 1e-4f)
        return false;

    const float tangent = getFOVTangent();
    const float aspect = (float)_resolution.x / (float)_resolution.y;
    const float2 plane = float2(dot(previousRelativePosition, previousRight) / (tangent * aspect), dot(previousRelativePosition, previousUp) / tangent) / forwardComponent;
    previousUV = float2(plane.x * 0.5f + 0.5f, 0.5f - plane.y * 0.5f);
    return all(previousUV >= 0.0f) && all(previousUV <= 1.0f);
}

// 이력을 Catmull-Rom(bilinear 9탭)으로 읽어 반환한다. 건너뛴 텍셀이 섞이면 음수 가중치와 유효 비율 나눗셈이 어긋나므로 bilinear 값을 반환한다.
float4 sampleCloudSkyHistory(uint historyIndex, float2 historyUV)
{
    const Texture2D<float4> historyTexture = getTexture(historyIndex);
    const float2 texelPosition = historyUV * float2(_cloudSkyResolution) - 0.5f;
    const float2 texelFraction = frac(texelPosition);
    const float2 baseTexelCentre = floor(texelPosition) + 0.5f;
    const float2 weight0 = texelFraction * (-0.5f + texelFraction * (1.0f - 0.5f * texelFraction));
    const float2 weight1 = 1.0f + texelFraction * texelFraction * (-2.5f + 1.5f * texelFraction);
    const float2 weight2 = texelFraction * (0.5f + texelFraction * (2.0f - 1.5f * texelFraction));
    const float2 weight3 = texelFraction * texelFraction * (-0.5f + 0.5f * texelFraction);
    // 가운데 두 텍셀은 bilinear 한 번으로 읽어 축마다 3탭이 된다.
    const float2 weight12 = weight1 + weight2;
    const float2 tapWeights[3] = { weight0, weight12, weight3 };
    const float2 tapTexelPositions[3] = { baseTexelCentre - 1.0f, baseTexelCentre + weight2 / weight12, baseTexelCentre + 2.0f };

    float4 filtered = 0.0f;
    float minValidRatio = 1.0f;
    [unroll]
    for (uint y = 0u; y < 3u; ++y)
    {
        [unroll]
        for (uint x = 0u; x < 3u; ++x)
        {
            const float2 tapUV = clampCloudSkyUV(float2(tapTexelPositions[x].x, tapTexelPositions[y].y) / float2(_cloudSkyResolution));
            const float4 tap = historyTexture.SampleLevel(bilinearRepeatSampler, tapUV, 0.0f);
            minValidRatio = min(minValidRatio, tap.a);
            filtered += tap * (tapWeights[x].x * tapWeights[y].y);
        }
    }
    if (minValidRatio < 1.0f - kMinHistoryValidRatio)
        return historyTexture.SampleLevel(bilinearRepeatSampler, historyUV, 0.0f);
    return float4(max(filtered.rgb, 0.0f), 1.0f);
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
    float cloudRelativeDistance = _atmosphereRadius;    // 카메라에서 구름층 대표 지점까지의 거리. 대기가 없으면 아주 먼 점으로 둔다.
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
        float cloudDistance;
        sky = calculateAtmosphereWithClouds(atmosphereRay, hitInfo.y, cloudStepJitter, cloudDistance);
        cloudRelativeDistance = hitInfo.x + cloudDistance;
    }

    float3 radiance = sky.inScattering;
    float3 transmittance = sky.transmittance;
    float2 previousUV;
    // 구름층의 점을 이전 카메라 기준으로 옮겨 카메라 이동의 시차를 보정한다. 바람에 의한 구름 이동은 보정하지 않는다.
    const float3 previousRelativePosition = rayDir * cloudRelativeDistance + (getViewPosition() - _cloudPreviousCameraWorldMatrix._41_42_43);
    if (_cloudHistoryValid != 0u && reprojectPreviousRelativePosition(previousRelativePosition, previousUV))
    {
        const float2 historyUV = clampCloudSkyUV(previousUV);
        const float4 historyRadiance = sampleCloudSkyHistory(_cloudSkyHistoryRadianceIndex, historyUV);
        const float4 historyTransmittance = sampleCloudSkyHistory(_cloudSkyHistoryTransmittanceIndex, historyUV);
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
