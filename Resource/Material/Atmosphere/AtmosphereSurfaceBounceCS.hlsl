#define ATMOSPHERE_FORCE_LUT
#include "Atmosphere/AtmosphereTransmittance.hlsl"
#include "Atmosphere/AtmosphereClouds.hlsl"
#include "ShadowCascades.hlsl"
#include "CommonMathConstant.hlsl"

cbuffer SurfaceBounceOutputConstants : register(b2)
{
    uint _surfaceBounceOutputUav;
};

float3 reconstructCascadePosition(float3 uvw, ShadowCascade c)
{
    return c._origin.xyz + c._right.xyz * ((2.0f * uvw.x - 1.0f) * c._right.w)
        + c._up.xyz * ((1.0f - 2.0f * uvw.y) * c._up.w) + c._forward.xyz * ((1.0f - uvw.z) * c._forward.w);
}

// 3점 Gauss–Legendre 적분입니다. 임의로 고른 위치와 가중치가 아니라, 적은 샘플로 적분을 근사하도록 정해진 조합
// 3점의 소멸계수를 더한 투과율을 반환
float3 surfaceSegmentTransmission(float3 a, float3 b)
{
    const float3 dir = b - a;
    const float distance = length(dir);
    const float4 column = distance * (
        atmosphereDensity(atmosphereHeight(a + dir * 0.1127016654f)) * (5.0f / 18.0f)
        + atmosphereDensity(atmosphereHeight(a + dir * 0.5f)) * (8.0f / 18.0f)
        + atmosphereDensity(atmosphereHeight(a + dir * 0.8872983346f)) * (5.0f / 18.0f));
    return exp(-atmosphereOpticalExtinction(column));
}

[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= SURFACE_BOUNCE_GRID * SURFACE_BOUNCE_GRID || id.y >= SURFACE_BOUNCE_GRID) 
        return;

    // 지형이나 물체가 반사한 태양빛이 주변 대기에 얼마나 도달하는지 미리 계산
    // 방향 정보를 저장하지 않으므로, 추후 Atmosphere에서 사용하는 이 반사광의 산란에는 모든 방향으로 동일하게 퍼진다는 **등방성 근사 1 / (4π)**를 사용

    const uint3 cell = uint3(id.x % SURFACE_BOUNCE_GRID, id.y, id.x / SURFACE_BOUNCE_GRID);
    const float3 uvw = (float3(cell) + 0.5f) / SURFACE_BOUNCE_GRID;
    const ShadowCascade shadowCascade = _shadowCascades[DK_LAST_SHADOW_CASCADE_INDEX];
    const float3 p = reconstructCascadePosition(uvw, shadowCascade);
    const float3 sunDir = atmosphereSunDirection();
    GPUASSERT(_surfaceBounceSamples <= SURFACE_BOUNCE_MAX_SAMPLES);
    const float scale = 2.0f * max(shadowCascade._right.w, shadowCascade._up.w) / SURFACE_BOUNCE_GRID;    // 긴 축 기준 격자 셀 한 칸의 크기입니다.
    GPUASSERT(scale >= SURFACE_BOUNCE_MIN_CELL_WORLD_SIZE);
    const float2 captureSize = 2.0f * float2(shadowCascade._right.w, shadowCascade._up.w);
    const float2 texelSize = captureSize / DK_SHADOW_CASCADE_MAP_SIZE;
    const float projectedTexelArea = texelSize.x * texelSize.y;
    const Texture2D<float4> surfaceDepth = getTexture(shadowCascade._depthIndex);
    const float depthBias = _shadowBias / shadowCascade._forward.w;
    const float3 sunIrradiance = atmosphereSunIrradiance();
    float3 bounce = 0.0f;
    if (_shadowCascadesEnabled != 0u)
    {
        [loop] 
        for (uint i = 0u; i < _surfaceBounceSamples; ++i)
        {
            const float u = (float(i) + 0.5f) / _surfaceBounceSamples;
            GPUASSERT((1.0f - u) > FLOAT_EPSILON);

            const float phi = 2.0f * PI * radicalInverse(i);
            // u = r²/(scale²+r²)를 r에 대하여 푼 것. 가까울 수록 많이 멀수록 덜 샘플링하는 식 (단 최대가 제한은 없음)
            const float radius = scale * sqrt(u / (1.0f - u));
            const float2 sampleUV = uvw.xy + float2(cos(phi), sin(phi)) * radius / captureSize;
            if (any(sampleUV < 0.0f) || any(sampleUV >= 1.0f))  // 샘플링 방식이 무한대거리까지 하므로 희박하지만 벗어날 수 있음
                continue;

            const uint2 pixel = uint2(sampleUV * DK_SHADOW_CASCADE_MAP_SIZE);
            GPUASSERT(all(pixel < DK_SHADOW_CASCADE_MAP_SIZE));
            const float4 albedo = getTexture(shadowCascade._albedoIndex).Load(int3(pixel, 0));
            if (albedo.a <= 0.0f) 
                continue;

            const float3 normalRaw = getTexture(shadowCascade._normalIndex).Load(int3(pixel, 0)).xyz;
            const float3 normal = normalRaw * rsqrt(max(dot(normalRaw, normalRaw), 1e-12f));
            const float sunCosine = dot(normal, sunDir);
            if (sunCosine <= FLOAT_EPSILON)
                continue;

            const float depth = surfaceDepth.Load(int3(pixel, 0)).x;
            const float3 surfaceUVW = float3((float2(pixel) + 0.5f) / DK_SHADOW_CASCADE_MAP_SIZE, depth);
            const float3 q = reconstructCascadePosition(surfaceUVW, shadowCascade);
            const float3 displacement = p - q;
            const float facingDistance = dot(normal, displacement);
            if (facingDistance <= 0.0f)
                continue;

            // 태양 쪽에서 캡처한 첫 표면의 깊이와 비교한다. 캡처에서 가려진 표면은 이 검사에 포함되지 않는다.
            const float3 visibilityRay = uvw - surfaceUVW;
            const float2 footprint = abs(visibilityRay.xy) * DK_SHADOW_CASCADE_MAP_SIZE;
            // 표면에서 복셀까지의 경로마다 최대 8회의 깊이 조회로 제한한다.
            const uint visibilityStepCount = min(8u, uint(ceil(max(footprint.x, footprint.y))));
            bool occluded = false;
            [loop]
            for (uint step = 0u; step < visibilityStepCount; ++step)
            {
                const float3 testUVW = surfaceUVW + visibilityRay * ((float(step) + 0.5f) / visibilityStepCount);
                const uint2 testPixel = min(uint2(testUVW.xy * DK_SHADOW_CASCADE_MAP_SIZE), DK_SHADOW_CASCADE_MAP_SIZE - 1u);
                if (all(testPixel == pixel))
                    continue;

                const float blockerDepth = surfaceDepth.Load(int3(testPixel, 0)).x;
                if (blockerDepth > testUVW.z + depthBias)
                {
                    occluded = true;
                    break;
                }
            }
            if (occluded)
                continue;

            const float distanceSquared = dot(displacement, displacement);
            const float distance = sqrt(distanceSquared);
            const float cosine = saturate(facingDistance / distance);
            // 실제 표면적이 같은 원판의 입체각을 면적으로 나눠, 근거리에서도 유한한 기하 가중치를 얻는다.
            const float radiusSquared = projectedTexelArea / (PI * sunCosine);
            const float diskEdgeDistance = sqrt(distanceSquared + radiusSquared);
            const float geometryWeight = 2.0f * cosine / (diskEdgeDistance * (diskEdgeDistance + distance));
            // radius인 원의 면적에 대한 u의 식으로 변형하면 u = r² / (s² + r2)이고, u가 0~1까지 100% 확률이므로
            // 반지름 r 이내에 샘플이 들어갈 확률 cdf(r) = u = r² / (s² + r2)이 된다고 바꿔생각할 수 있음 (r을 s로 두면 50%)
            // cdf를 미분하면 pdf가 되고 r² = A/PI를 이용하면 아래식을 유도할 수 있음
            const float inversePdf = PI * scale * scale / ((1.0f - u) * (1.0f - u));
            const float metallic = saturate(getTexture(shadowCascade._materialIndex).Load(int3(pixel, 0)).x);
            const float cloudTransmittance = sampleCloudSunTransmittance(q, atmosphereHeight(q), sunDir);
            // 태양 입사 코사인과 캡처 평면에서 실제 표면적으로의 변환이 상쇄된다.
            const float3 reflectedRadiance = sunIrradiance * getSunTransmittance(q, sunDir) * cloudTransmittance * (albedo.rgb / PI) * (1.0f - metallic);
            bounce += reflectedRadiance * surfaceSegmentTransmission(q, p) * (geometryWeight * inversePdf / _surfaceBounceSamples);
        }
    }

    GPUASSERT(all(isfinite(bounce)) && all(bounce >= 0.0f));

    // P로 들어오는 표면 반사광을 방향에 대해 합친 값의 근사치
    const RWTexture2D<float4> output = getTextureRW(_surfaceBounceOutputUav);
    output[id.xy] = float4(bounce, 1);
}
