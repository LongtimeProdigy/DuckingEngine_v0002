#include "Atmosphere/AtmosphereClouds.hlsl"

cbuffer CloudShadowOutputConstants : register(b2)
{
    uint _cloudShadowUav;
};

// 간격이 성기면 해가 천천히 질 때 샘플이 구름 경계를 건너뛰며 밝기가 튀므로, 경로가 가장 긴 낮은 태양에서도 충분히 촘촘하도록 고정한다.
static const uint cloudShadowStepCount = 256u;

// 광선이 구름층을 통과하는 전체 구간의 광학 깊이 τ = β·∫ρ ds를 반환한다.
float cloudShadowOpticalDepth(float3 positionRelative, float3 direction)
{
    const float4 intervals = cloudRayIntervals(positionRelative, direction, FLOAT_MAX);
    float columnDensity = 0.0f;
    [unroll]
    for (uint intervalIndex = 0; intervalIndex < 2; ++intervalIndex)
    {
        const float start = intervals[intervalIndex * 2];
        const float lengthMetres = intervals[intervalIndex * 2 + 1] - start;
        if (lengthMetres <= 0.0f)
            continue;

        // 맵의 한 텍셀은 구름층 밖에서 전체 구간을 보므로, 시작점에 샘플을 몰지 않고 균등하게 나눈다.
        const float stepLength = lengthMetres / cloudShadowStepCount;
        [loop]
        for (uint step = 0; step < cloudShadowStepCount; ++step)
        {
            const float3 p = positionRelative + direction * (start + (step + 0.5f) * stepLength);
            columnDensity += cloudDensity(p, atmosphereHeight(p)) * stepLength;
        }
    }
    return _cloudExtinction * columnDensity;
}

[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= DK_CLOUD_SHADOW_SIZE || id.y >= DK_CLOUD_SHADOW_SIZE)
        return;

    // 태양 쪽에서 행성을 내려다본 평행 투영 맵이다. 텍스처 중심(uv 0.5, 0.5)이 카메라 위치이고, 한 변은 DK_CLOUD_SHADOW_SIZE칸이다.
    // 각 텍셀은 태양 광선 한 줄을 대표하며, 그 광선이 구름층을 지날 때의 투과율을 R = 태양 반대쪽(-s), G = 태양 쪽(+s)으로 나눠 저장한다.
    // 읽는 쪽은 점이 구름층 아래면 G만, 위에서 층을 향하면 R·G를 쓴다. 따라서 맵이 놓이는 평면은 광선의 앞/뒤 경계가 되도록 반드시 행성 중심 C를 지나는 평면(s에 수직)으로 잡는다.

    const float3 sunDirection = atmosphereSunDirection();
    const float3 shadowUp = cross(sunDirection, float3(1.0f, 0.0f, 0.0f));
    const float texelWorldSize = _cloudWeatherPeriod / DK_CLOUD_SHADOW_SIZE;
    const float2 texelPostionOnPlane = (float2(id.xy) + 0.5f - 0.5f * DK_CLOUD_SHADOW_SIZE) * texelWorldSize; // 중점이 카메라 위치(0, 0)이게 offset함
    const float3 closestPoint = float3(texelPostionOnPlane.x, 0.0f, 0.0f) + shadowUp * texelPostionOnPlane.y + sunDirection * dot(_planetCentre, sunDirection);

    // 행성 중심에 가장 가까운 점을 기준으로 광선 양쪽의 구름 투과율을 각각 저장한다.
    const float backDepth = cloudShadowOpticalDepth(closestPoint, -sunDirection);
    const float frontDepth = cloudShadowOpticalDepth(closestPoint, sunDirection);
    getTextureRW(_cloudShadowUav)[id.xy] = float4(exp(-float2(backDepth, frontDepth)), 0.0f, 0.0f);
}
