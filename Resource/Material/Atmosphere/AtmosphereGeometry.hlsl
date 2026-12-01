#ifndef ATMOSPHERE_GEOMETRY_HLSL
#define ATMOSPHERE_GEOMETRY_HLSL
#include "CommonMathConstant.hlsl"
#include "Atmosphere/AtmosphereParameters.hlsl"

// cameraRelativePosition을 _densityReferenceRadius기준의 높이로 변경
float atmosphereHeight(float3 cameraRelativePosition)
{
    // 이 함수는 아래식을 구하는 게 전부이지만, float 정밀도를 개선하기 식을 변형함
    // length(cameraRelativePosition - _planetCentre) - _densityReferenceRadius

    const float3 cameraRadial = -_planetCentre;
    const float3 radial = cameraRadial + cameraRelativePosition;
    const float nearCameraRange = 0.1f * _densityReferenceRadius;
    if (dot(cameraRelativePosition, cameraRelativePosition) > nearCameraRange * nearCameraRange)    // 카메라로부터 멀리(표준 반지름의 10%)진 경우 정밀도가 떨어져도 비슷하니 그냥 계산
        return length(radial) - _densityReferenceRadius;

    // 카메라 근처인 경우 정밀도가 중요해지니 정밀도를 고려한 계산한다.
    // _cameraAltitude가 매우큰 경우 cameraRelativePosition에서 이미 부동소수점 오차가 엄청나게 크게 나온다. 이에 따라 아래 계산식이 꽤 큰 오차율을 뱉을 수 있으므로 clamp를 한다.
    const float numerator = dot(cameraRelativePosition, cameraRelativePosition) + 2.0f * dot(cameraRelativePosition, cameraRadial) + _cameraAltitude * (2.0f * _densityReferenceRadius + _cameraAltitude);
    GPUASSERT(length(radial) + _densityReferenceRadius > 0.0f);
    return numerator / (length(radial) + _densityReferenceRadius);//clamp(, 0, _atmosphereRadius - _densityReferenceRadius);
}

// positionRalative길이의 방사방향을 direction방향으로의 길이를 반환
float atmosphereRadialProjection(float3 positionRelative, float3 direction, float height)
{
    const float radius = _densityReferenceRadius + height;
    const float radialProjection = dot(positionRelative - _planetCentre, direction);
    GPUASSERT(radius > 0.0f && abs(radialProjection) <= radius * (1.0f + FLOAT_EPSILON), float4(radialProjection, radius, height, length(direction)));
    // A normalized ray at the radial pole can exceed the radius by float roundoff.
    return clamp(radialProjection, -radius, radius);
}

// 크기가 비슷한 값끼리 빼지 않도록 한 근을 먼저 구하고, 두 근의 곱으로 나머지를 구한다.
float2 solveSphereIntersectionRoots(float radialDot, float c, float sqrtDiscriminant)
{
    const float q = -radialDot - (radialDot >= 0.0f ? sqrtDiscriminant : -sqrtDiscriminant);
    const float otherRoot = abs(q) > 1e-10f ? c / q : -radialDot;
    return float2(min(q, otherRoot), max(q, otherRoot));
}

float2 raySphere(const float3 sphereCentre, const float sphereRadius, const float3 rayOrigin, const float3 rayDir)
{
    const float3 radial = rayOrigin - sphereCentre;
    const float altitude = atmosphereHeight(rayOrigin) + (_densityReferenceRadius - sphereRadius);
    const float c = altitude * (2.0f * sphereRadius + altitude);
    const float b = dot(radial, rayDir);
    float determinant;
    if (altitude <= 0.1f * sphereRadius)
    {
        // Near a shell, the stable altitude keeps c small without subtracting two rounded radii.
        determinant = mad(b, b, -c);
    }
    else
    {
        // A far tangent ray makes b*b and c almost equal. Use the perpendicular distance instead.
        const float impact = length(cross(radial, rayDir));
        determinant = (sphereRadius - impact) * (sphereRadius + impact);
    }
    if (determinant < 0.0f)
        return float2(FLOAT_MAX, 0);
    const float2 hits = solveSphereIntersectionRoots(b, c, sqrt(determinant));
    if (hits.y <= 0.0f)
        return float2(FLOAT_MAX, 0);
    const float entry = max(hits.x, 0.0f);
    return float2(entry, max(hits.y - entry, 0.0f));
}

#endif
