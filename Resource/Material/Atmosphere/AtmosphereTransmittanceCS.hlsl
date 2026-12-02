#ifndef ATMOSPHERE_TRANSMITTANCE_CS_HLSL
#define ATMOSPHERE_TRANSMITTANCE_CS_HLSL

#include "Atmosphere/AtmosphereTransmittance.hlsl"

cbuffer AtmosphereLutOutputConstants : register(b2)
{
    uint _atmosphereLutUav;
};

// 경로를 따라 레일리·미·두 흡수층의 밀도를 적응형으로 적분해 float4로 반환한다.
float4 integrateAtmosphereOpticalDepth(float heightAtReference, float radialDot, float pathLength)
{
    if (pathLength <= 0.0f)
        return 0.0f;

    float4 result = 0.0f;

    const float3 betaR = atmosphereRayleighScattering();
    const float3 betaM = atmosphereMieExtinction();
    const float3 absorption0 = atmosphereAbsorptionExtinction(0u);
    const float3 absorption1 = atmosphereAbsorptionExtinction(1u);
    const float4 betaMax = float4(
        max(betaR.x, max(betaR.y, betaR.z)), max(betaM.x, max(betaM.y, betaM.z)),
        max(absorption0.x, max(absorption0.y, absorption0.z)), max(absorption1.x, max(absorption1.y, absorption1.z))
        );

    uint visitedNodes = 0u;
    float3 stack[12];   // x는 startpoint, y는 nextpoint, z는 depth
    [loop]
    for (uint seed = 0u; seed < _opticalDepthPointCount; ++seed)
    {
        uint remainStackCount = 1u;
        stack[0] = float3(pathLength * (float(seed) / _opticalDepthPointCount), pathLength * (float(seed + 1u) / _opticalDepthPointCount), 0.0f);
        [loop]
        while (remainStackCount > 0u)
        {
            ++visitedNodes;
            const float3 node = stack[--remainStackCount];
            const float startPos = node.x;
            const float endPos = node.y;
            const float midPos = 0.5f * (startPos + endPos);
            const float length = endPos - startPos;
            const uint depth = uint(node.z);

            // 중점의 Density
            const float4 midDensity = atmosphereDensity(atmosphereHeightOnRay(heightAtReference, radialDot, midPos)) * length;
            const float geometrySplit = atmosphereSplitPoint(heightAtReference, radialDot, startPos, endPos);

            if (geometrySplit >= 0.0f)
            {
                if (depth < _integrationMaxDepth && visitedNodes + remainStackCount + (_opticalDepthPointCount - seed - 1u) + 2u <= _opticalNodeBudget)
                {
                    stack[remainStackCount++] = float3(geometrySplit, endPos, depth + 1u);
                    stack[remainStackCount++] = float3(startPos, geometrySplit, depth + 1u);
                }
                else
                    result += midDensity;
            }
            else
            {
                // split 양 구간의 중점의 Density 합
                const float4 left = atmosphereDensity(atmosphereHeightOnRay(heightAtReference, radialDot, 0.5f * (startPos + midPos)))  * (midPos - startPos);
                const float4 right = atmosphereDensity(atmosphereHeightOnRay(heightAtReference, radialDot, 0.5f * (midPos + endPos))) * (endPos - midPos);
                const float4 fine = left + right;
                GPUASSERT(all(isfinite(fine)) && all(fine >= 0));

                const float4 opticalDepthError = abs(fine - midDensity) * betaMax;
                // 길이가 짧을수록 절대 허용 오차도 줄이고, opticalDepth의 값이 작을수록 절대 허용 오차도 줄인다. 즉, 값이 작을수록 오차도 엄격하게 적용한다.
                // 첫항: 구간 길이에 비례해 배분한 절대 허용 오차, 둘째 항: 적분값 크기에 비례하는 상대 허용 오차
                const float4 tolerance = 1e-5f * (length / pathLength) + _integrationRelativeTolerance * (fine * betaMax);
                const bool needsSplit = any(opticalDepthError > tolerance);
                // [(_opticalDepthPointCount - seed - 1u) : 아직 시작하지 않은 sement 수] + [2u : 이번에 추가 될 left, right node 2개]
                if (needsSplit && depth < _integrationMaxDepth && midPos > startPos && midPos < endPos && visitedNodes + remainStackCount + (_opticalDepthPointCount - seed - 1u) + 2u <= _opticalNodeBudget)
                {
                    stack[remainStackCount++] = float3(midPos, endPos, depth + 1u);
                    stack[remainStackCount++] = float3(startPos, midPos, depth + 1u);
                }
                else
                    result += fine;
            }
        }
    }

    return result;
}

[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= ATMOSPHERE_LUT_WIDTH || id.y >= ATMOSPHERE_LUT_HEIGHT) 
        return;

    // uv.x의 의미는 방사방향과 rayDir의 내적 mu이다. 1은 방사방향, 0.5는 방사방향과 수직, 0은 행성 중심방향 (rayDir은 sunDir을 시뮬레이션 한 방향)
    // uv.y의 의미는 transitionRadius가 0, atmosphereRadius가 1이라고 할때 그 사이의 높이
    // 따라서 output texture의 x축 한 줄(0~1로 이동)이 의미하는 바는 uv.y * (atmosphereRadius - transitionRadius) 높이에서 sunDir이 행성 중심방향에서 -> 방사방향으로 이동할때 OpticalDepth의 값

    // 주의. output의 opticalDepth는 특정 높이에서 행성을 투과하는 OpticalDepth를 구하기 때문에
    // SunDir방향에 물체가 있다면 실제로는 OpticalDepth를 계산하는 거리가 p부터 물체까지의 거리이지만 texture를 샘플링하게되면 행성을 투과하는 OpticalDepth를 가져가므로 부정확함
        
    const float2 uv = float2(id.xy) / float2(ATMOSPHERE_LUT_WIDTH - 1u, ATMOSPHERE_LUT_HEIGHT - 1u);
    // uv.y의 0은 transitionradius 높이를 가리키기 때문에 referenceheight로 변환하기 위해서는 atmosphereTransitionHeight()를 더해야함
    GPUASSERT(_densityTransitionRadius < _densityReferenceRadius);
    GPUASSERT(uv.y * uv.y <= 1.0f);
    const float heightAtReference = atmosphereTransitionHeight() + uv.y * uv.y * (_atmosphereRadius - _densityTransitionRadius); //uv.y²로 높이를 배치해 전환 경계 근처에 샘플이 집중됨
    GPUASSERT(heightAtReference <= (_atmosphereRadius - _densityReferenceRadius));

    const float horizon = atmosphereHorizonCosine(heightAtReference);   // heightAtReference에서 transitionRadius구에 접선하는 선분과 방사방향과의 mu
    const float s = 2.0f * uv.x - 1.0f;
    // uv.x < 0.5인 구간은 horizon~180까지 보간, uv.x >= 0.5인 구간은 0~horizon 까지 보간
    // 아래는 mu = dot(normalize(p - planetCentre), rayDir);
    const float mu = s >= 0.0f ? lerp(horizon, 1.0f, s * s) : lerp(horizon, -1.0f, s * s);   // s²를 이용해서 접선부근(uv.x == 0.5)에서 샘플이 집중됨, s==0은 구에 접함
    const float height = _densityReferenceRadius + heightAtReference;
    const float radialDot = height * mu;
    const float pathLength = atmosphereTopDistance(heightAtReference, radialDot);
    const float4 densityColumns = integrateAtmosphereOpticalDepth(heightAtReference, radialDot, pathLength);

    const RWTexture2D<float4> output = getTextureRW(_atmosphereLutUav);
    output[id.xy] = densityColumns;
}

#endif
