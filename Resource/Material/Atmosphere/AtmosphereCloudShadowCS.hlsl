#include "Atmosphere/AtmosphereClouds.hlsl"

cbuffer CloudShadowOutputConstants : register(b2)
{
    uint _cloudShadowUav;
};

[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= DK_CLOUD_SHADOW_SIZE || id.y >= DK_CLOUD_SHADOW_SIZE)
        return;

    const float3 sunDirection = atmosphereSunDirection();
    const float3 shadowUp = cross(sunDirection, float3(1.0f, 0.0f, 0.0f));
    const float texelWorldSize = _cloudWeatherPeriod / DK_CLOUD_SHADOW_SIZE;
    const float2 texelPostionOnPlane = (float2(id.xy) + 0.5f - 0.5f * DK_CLOUD_SHADOW_SIZE) * texelWorldSize; // 중점이 카메라 위치(0, 0)이게 offset함
    const float3 closestPoint = float3(texelPostionOnPlane.x, 0.0f, 0.0f) + shadowUp * texelPostionOnPlane.y + sunDirection * dot(_planetCentre, sunDirection);

    // 행성 중심에 가장 가까운 점을 기준으로 광선 양쪽의 구름 투과율을 각각 저장한다.
    const float backDepth = cloudSunOpticalDepth(closestPoint, -sunDirection, FLOAT_MAX, cloudSunStepCount);
    const float frontDepth = cloudSunOpticalDepth(closestPoint, sunDirection, FLOAT_MAX, cloudSunStepCount);
    getTextureRW(_cloudShadowUav)[id.xy] = float4(exp(-float2(backDepth, frontDepth)), 0.0f, 0.0f);
}
