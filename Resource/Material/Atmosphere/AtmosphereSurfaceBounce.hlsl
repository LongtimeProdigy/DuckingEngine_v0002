#ifndef ATMOSPHERE_SURFACE_BOUNCE_HLSL
#define ATMOSPHERE_SURFACE_BOUNCE_HLSL
#include "Atmosphere/AtmosphereParameters.hlsl"
#include "ShadowCascades.hlsl"

// p위치에서 태양에 의한 지면 반사광을 반환
float3 atmosphereSurfaceBounce(float3 p)
{
    if (_shadowCascadesEnabled == 0u || _surfaceBounceStrength <= 0.0f)
        return 0.0f;

    const ShadowCascade shadowCascade = _shadowCascades[DK_LAST_SHADOW_CASCADE_INDEX];
    const float3 uvw = convertCascadeCoordinates(p, shadowCascade);
    if (isInsideShadowCascade(uvw) == false)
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
