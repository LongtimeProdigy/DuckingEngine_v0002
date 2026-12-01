#ifndef ATMOSPHERE_SURFACE_LIGHTING_HLSL
#define ATMOSPHERE_SURFACE_LIGHTING_HLSL
#include "CommonTexture.hlsl"
#include "Atmosphere/AtmosphereParameters.hlsl"


float3 atmosphereSurfaceCoordinates(float3 p)
{
    const float3 local = p - _surfaceOrigin.xyz;
    return float3(0.5f + 0.5f * dot(local, _surfaceRight.xyz) / max(_surfaceRight.w, 1e-6f),
                  0.5f - 0.5f * dot(local, _surfaceUp.xyz) / max(_surfaceUp.w, 1e-6f),
                  1.0f - dot(local, _surfaceForward.xyz) / max(_surfaceForward.w, 1e-6f));
}

bool atmosphereInsideSurfaceCapture(float3 uvw)
{
    return all(uvw >= 0.0f) && all(uvw <= 1.0f);
}
float atmosphereSurfaceShadowTap(float3 uvw)
{
    if (atmosphereInsideSurfaceCapture(uvw) == false)
        return 1.0f;
    const uint2 pixel = min(uint2(uvw.xy * _surfaceMapSize), _surfaceMapSize - 1u);
    const float covered = getTexture(_surfaceAlbedoIndex).Load(int3(pixel, 0)).a;
    if (covered <= 0.0f)
        return 1.0f; // Empty texels are gas, never an implicit planet surface.
    const float depth = getTexture(_surfaceDepthIndex).Load(int3(pixel, 0)).x;
    // Bias the receiver toward the light (toward larger reversed depth).
    return uvw.z >= depth - max(_surfaceBias, 0.0f) / max(_surfaceForward.w, 1e-6f) ? 1.0f : 0.0f;
}
float3 atmosphereCascadeCoordinates(float3 cameraRelativePosition, SurfaceShadowCascade c)
{
    const float3 local = cameraRelativePosition - c._origin.xyz;
    const float u = 0.5f + 0.5f * dot(local, c._right.xyz) / max(c._right.w, 1e-6f);
    const float v = 0.5f - 0.5f * dot(local, c._up.xyz) / max(c._up.w, 1e-6f);
    const float w = 1.0f - dot(local, c._forward.xyz) / max(c._forward.w, 1e-6f);
    return float3(u, v, w);
}
float atmosphereCascadeTap(float3 uvw, SurfaceShadowCascade c)
{
    if (atmosphereInsideSurfaceCapture(uvw) == false)
        return 1.0f;

    GPUASSERT(c._mapSize >= 1);
    GPUASSERT(all(uint2(uvw.xy * c._mapSize) < c._mapSize));   //위에서 atmosphereInsideSurfaceCapture를 이미 한 이상 mapsize보다 커질수가 없음
    const uint2 pixel = uint2(uvw.xy * c._mapSize);
    // Cascade selection can differ between lanes in a pixel/compute wave.
    const float covered = getTexture(NonUniformResourceIndex(c._albedoIndex)).Load(int3(pixel, 0)).a;
    if (covered <= 0.0f)
        return 1.0f;

    const float depth = getTexture(NonUniformResourceIndex(c._depthIndex)).Load(int3(pixel, 0)).x;
    GPUASSERT(_surfaceBias >= 0.f);
    GPUASSERT(c._forward.w >= 1e-6f);
    return (uvw.z >= (depth - _surfaceBias / c._forward.w)) ? 1.0f : 0.0f;
}
float atmosphereCascadedVisibility(float3 cameraRelativePosition, bool filtered)
{
    GPUASSERT(_shadowCascadeCount <= DK_ATMOSPHERE_SHADOW_CASCADE_COUNT);
    float visibility = 0.0f;
    float remaining = 1.0f;
    [loop]
    for (uint i = 0u; i < _shadowCascadeCount; ++i)
    {
        const SurfaceShadowCascade c = _shadowCascades[i];
        const float3 uvw = atmosphereCascadeCoordinates(cameraRelativePosition, c);
        if (atmosphereInsideSurfaceCapture(uvw) == false)
            continue;

        // Blend into the next enclosing cascade; the last one fades to unshadowed.
        const float edge = min(min(uvw.x, 1.0f - uvw.x), min(uvw.y, 1.0f - uvw.y));
        GPUASSERT(_shadowCascadeBlend >= 0.0f && _shadowCascadeBlend <= 0.5f);
        GPUASSERT(c._mapSize >= 1.0f);
        const float band = max(_shadowCascadeBlend, 2.0f / float(c._mapSize));
        const float weight = smoothstep(0.0f, band, edge);
        if (weight <= 0.0f)
            continue;

        float sampleVisibility = 0.0f;
        if (filtered)
        {
            const float delta = 0.5f / float(c._mapSize);
            [unroll] 
            for (uint tap = 0u; tap < 4u; ++tap)
            {
                const float2 offset = float2((tap & 1u) ? delta : -delta, (tap & 2u) ? delta : -delta);
                sampleVisibility += atmosphereCascadeTap(uvw + float3(offset, 0), c) * 0.25f;
            }
        }
        else
        {
            sampleVisibility = atmosphereCascadeTap(uvw, c);
        }

        // All cascades share depth coverage. Fade once per sample at the depth boundary.
        const float depthWeight = smoothstep(0.0f, 0.01f, min(uvw.z, 1.0f - uvw.z));
        sampleVisibility = lerp(1.0f, sampleVisibility, depthWeight);
        visibility += remaining * weight * sampleVisibility;
        remaining *= 1.0f - weight;
        if (remaining <= 0.0f)
            break;
    }
    return visibility + remaining;
}
// cameraRelativePosition위치의 depth가 실제 그림자보다 멀면 0, 가까우면 1
float atmosphereSurfaceSunVisibility(float3 cameraRelativePosition)
{
    if (_atmosphereSamplingMode == ATMOSPHERE_PREVIEW && _previewAtmosphereShadows == 0u)
        return 1.0f;
    if (_surfaceMapEnabled == 0u || _surfaceShadowStrength <= 0.0f) 
        return 1.0f;
    if (_shadowCascadeCount > 0u)
        return lerp(1.0f, atmosphereCascadedVisibility(cameraRelativePosition, false), saturate(_surfaceShadowStrength));
    return lerp(1.0f, atmosphereSurfaceShadowTap(atmosphereSurfaceCoordinates(cameraRelativePosition)), saturate(_surfaceShadowStrength));
}

// p위치에서 태양에 의한 지면 반사광을 반환
float3 atmosphereSurfaceBounce(float3 p)
{
    if (_surfaceMapEnabled == 0u || _surfaceBounceStrength <= 0.0f) 
        return 0.0f;

    const float3 uvw = atmosphereSurfaceCoordinates(p);
    if (atmosphereInsideSurfaceCapture(uvw) == false) 
        return 0.0f;

    const float3 grid = uvw * SURFACE_BOUNCE_GRID - 0.5f;
    const int3 base = int3(floor(grid));
    const float3 f = frac(grid);
    float3 result = 0.0f;
    const Texture2D<float4> field = getTexture(_surfaceBounceIndex);
    [unroll]
    for (uint i = 0u; i < 8u; ++i)
    {
        const int3 offset = int3(i & 1u, (i >> 1u) & 1u, (i >> 2u) & 1u);
        const int3 cell = clamp(base + offset, 0, int(SURFACE_BOUNCE_GRID) - 1);
        const float3 weight = lerp(1.0f - f, f, float3(offset));
        result += field.Load(int3(cell.x + cell.z * int(SURFACE_BOUNCE_GRID), cell.y, 0)).rgb * weight.x * weight.y * weight.z;
    }

    GPUASSERT(all(isfinite(result)) && all(result >= 0.0f), float4(result, _surfaceBounceStrength));
    return result * _surfaceBounceStrength;
}
#endif
