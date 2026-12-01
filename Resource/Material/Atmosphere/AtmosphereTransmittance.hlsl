#ifndef ATMOSPHERE_TRANSMITTANCE_HLSL
#define ATMOSPHERE_TRANSMITTANCE_HLSL
#include "CommonTexture.hlsl"
#include "Atmosphere/AtmosphereGeometry.hlsl"
#include "CommonMathConstant.hlsl"

static const float3 gStandardBetaR = float3(3.8e-6f, 13.5e-6f, 33.1e-6f);
static const float3 gStandardBetaM = float3(21e-6f, 21e-6f, 21e-6f);

// Rayleigh의 산란계수 또는 소멸계수 (레일리는 흡수계수가 0이므로 사실상 소멸계수 == 산란계수)
float3 atmosphereRayleighScattering()
{
    GPUASSERT(_scatteringScale >= 0);
    GPUASSERT(_rayleighScale >= 0);
    return gStandardBetaR * _scatteringScale * _rayleighScale;
}
// Mie의 산란계수
float3 atmosphereMieScattering()
{
    GPUASSERT(_scatteringScale >= 0);
    GPUASSERT(_mieScale >= 0);
    return gStandardBetaM * _scatteringScale * _mieScale;
}
// Mie의 소멸계수 (산란계수 + 흡수계수)
float3 atmosphereMieExtinction()
{
    GPUASSERT(_scatteringScale >= 0);
    GPUASSERT(_mieScale >= 0);
    GPUASSERT(_mieAbsorptionScale >= 0);
    return gStandardBetaM * _scatteringScale * (_mieScale + _mieAbsorptionScale);
}
// 흡수 레이어의 소멸계수, 순수 흡수 성분 (ex. 오존층)
float3 atmosphereAbsorptionExtinction(uint layer)
{
    GPUASSERT(_scatteringScale >= 0);
    GPUASSERT(all(_absorptionLayers[layer]._extinction >= 0));
    GPUASSERT(_absorptionLayers[layer]._strength >= 0);
    return _absorptionLayers[layer]._extinction * _absorptionLayers[layer]._strength * _scatteringScale;
}
// 흡수층에서 흡수밀도의 비율을 높이에 따라 반환 (흡수율이 아님!)
float atmosphereAbsorptionDensity(float heightAtReference, uint layer)
{
    GPUASSERT(_absorptionLayers[layer]._lowerWidth > 0);
    GPUASSERT(_absorptionLayers[layer]._upperWidth > 0);
    const float peakHeightAtReference = _absorptionLayers[layer]._peakRadius - _densityReferenceRadius;
    const float delta = heightAtReference - peakHeightAtReference;
    const float width = delta < 0.0f ? _absorptionLayers[layer]._lowerWidth : _absorptionLayers[layer]._upperWidth;
    return saturate(1.0f - (abs(delta) / width));
}

// columns가 한 지점의 밀도이면 소멸계수가 반환
// comumns가 거리에 적분된 밀도이면 opticalDepth가 반환 (이유는 반환된 밀도를 거리로 적분하면 그게 opticalDepth이니까)
float3 atmosphereOpticalExtinction(float4 columns)
{
    return atmosphereRayleighScattering() * columns.x + atmosphereMieExtinction() * columns.y + atmosphereAbsorptionExtinction(0u) * columns.z + atmosphereAbsorptionExtinction(1u) * columns.w;
}

float3 integrateAtmosphereIntervalTransmittance(float3 opticalDepth, float3 extinction, float3 transmittance, float segmentLength)
{
    // 광학 깊이가 작으면 1 - 투과율에서 정밀도가 떨어지므로 급수 근사를 사용한다.
    return float3(
        opticalDepth.x < FLOAT_EPSILON ? segmentLength * (1.0f - 0.5f * opticalDepth.x) : (1.0f - transmittance.x) / extinction.x,
        opticalDepth.y < FLOAT_EPSILON ? segmentLength * (1.0f - 0.5f * opticalDepth.y) : (1.0f - transmittance.y) / extinction.y,
        opticalDepth.z < FLOAT_EPSILON ? segmentLength * (1.0f - 0.5f * opticalDepth.z) : (1.0f - transmittance.z) / extinction.z);
}

float atmosphereRayleighPhase(float mu)
{
    return 3.0f / (16.0f * PI) * (1.0f + mu * mu);
}
float atmosphereMiePhase(float mu)
{
    const float g = clamp(_mieAnisotropy, -0.95f, 0.95f);
    return (1.0f - g * g) / (4.0f * PI * pow(max(1.0f + g * g - 2.0f * g * mu, 1e-4f), 1.5f));
}

// _densityReferenceRadius을 기준으로 _densityTransitionRadius의 높이를 반환
float atmosphereTransitionHeight()
{
    GPUASSERT(_densityTransitionRadius < _densityReferenceRadius);
    return _densityTransitionRadius - _densityReferenceRadius;
}

// rayleigh, mie 밀도 반환
float2 atmosphereExponentialDensity(float heightAtReference)
{
    GPUASSERT(_rayleighHeight > 0);
    GPUASSERT(_mieHeight > 0);
    return exp(min(-heightAtReference / float2(_rayleighHeight, _mieHeight), 50.0f));
}

// 주어진 고도에서 Rayleigh·Mie·두 흡수층의 상대 밀도를 반환합니다.
// x : Rayleigh 밀도, y : Mie 밀도, z : 흡수층 0의 밀도, w : 흡수층 1의 밀도
float4 atmosphereDensity(float heightAtReference)
{
    const float transitionHeightAtReference = atmosphereTransitionHeight();
    // transitionRadius 이상이면 기존 계수로 상대밀도를 계산
    if (heightAtReference >= transitionHeightAtReference)
        return float4(atmosphereExponentialDensity(heightAtReference), atmosphereAbsorptionDensity(heightAtReference, 0u), atmosphereAbsorptionDensity(heightAtReference, 1u));

    GPUASSERT(_densityTransitionRadius > 0);

    // transtionRadius 미만이면 근사식으로 계산
    // 근사식 : transitionHeight위치의 밀도 * (1 + heightAtTransition / H - heightAtTransition² / (2 * H * _densityTransitionRadius)); (H는 각각 _rayleighHeight, _mieHeight이다)
    GPUASSERT(transitionHeightAtReference - heightAtReference >= 0.f && transitionHeightAtReference - heightAtReference <= _densityTransitionRadius);
    const float heightAtTransition = transitionHeightAtReference - heightAtReference;
    const float2 compression = 1.0f + heightAtTransition * (1.0f - 0.5f * heightAtTransition / _densityTransitionRadius) / float2(_rayleighHeight, _mieHeight);
    return float4(atmosphereExponentialDensity(transitionHeightAtReference) * compression, atmosphereAbsorptionDensity(heightAtReference, 0u), atmosphereAbsorptionDensity(heightAtReference, 1u));
}

// 광선 원점에서 t만큼 이동한 위치의 고도를 계산합니다. 고도 기준은 _densityReferenceRadius입니다.
float atmosphereHeightOnRay(float heightAtReference, float radialDot, float t)
{
    // 반환값 : h(t), 광선 원점에서 t만큼 이동한 고도 : r(t), 기준 반지름 : R (여기선 _densityReferenceRadius)
    // h(t) = r(t)-R를 구하는 게 원래 식이지만 정밀도 문제로 (r(t)²-R²) / (r(t)+R) 형태로 변환해서 계산
    const float numerator = heightAtReference * (2.0f * _densityReferenceRadius + heightAtReference) + t * (2.0f * radialDot + t);
    const float radius = sqrt(max(_densityReferenceRadius * _densityReferenceRadius + numerator, 0.0f));
    return numerator / max(radius + _densityReferenceRadius, 1e-10f);
}

// 흡수층 경계 구와 광선이 만나는 두 거리를 정밀도 손실을 줄여 계산한다.
float2 atmosphereAbsorptionSphereHits(float heightAtReference, float radialDot, float radius)
{
    if (radius <= 0.0f)
        return float2(1e30f, -1e30f);

    GPUASSERT(_densityReferenceRadius >= 0);

    const float height = _densityReferenceRadius + heightAtReference;
    GPUASSERT(height - abs(radialDot) >= 0);
    const float triangleHeight = sqrt((height - abs(radialDot)) * (height + abs(radialDot)));    // 파타고라스 정리
    if (triangleHeight > radius)    // 흡수층 경계 구와 만나지 않음
        return float2(1e30f, -1e30f);

    GPUASSERT(radius - triangleHeight >= 0);
    const float root = sqrt((radius - triangleHeight) * (radius + triangleHeight));
    const float h = heightAtReference - (radius - _densityReferenceRadius); // height - radius지만 정밀도 문제로 이렇게 계산
    const float c = h * (2.0f * radius + h);
    return solveSphereIntersectionRoots(radialDot, c, root);
}

// 적분 구간 안에서 밀도 변화의 중요한 지점을 찾아, 분할할 위치 t를 반환
float atmosphereSplitPoint(float heightAtReference, float radialDot, float startPos, float endPos)
{
    // radialDot은 방사방향을 rayDir로 투영했을 때의 거리 == 행성 중심에서 rayDir에 수선의 발을 내렸을때 만나는 지점까지의 거리
    // 즉, rayDir 방향에서 행성 중심까지 가장 가까운 위치. 즉 밀도가 가장 높은 부분

    const float margin = max((endPos - startPos) * 1e-5f, 1e-10f);

    // 1순위 : 구간 안에 radialDot이 있으면 그곳을 반환 (radialDot은 rayOrigin과 행성 중심에서 ray에 수선의 발을 내려서 직교하는 점까지의 거리)
    if (-radialDot > startPos + margin && -radialDot < endPos - margin)
        return -radialDot;

    // _densityTransitionRadius 구와 접하는 점 구하기
    const float heightAtTransition = heightAtReference - atmosphereTransitionHeight();
    const float c = heightAtTransition * (2.0f * _densityTransitionRadius + heightAtTransition); // 정밀도 때문에 이렇게 계산
    const float det = radialDot * radialDot - c;
    if (det >= 0.0f)
    {
        // 2순위 : transitionRadius와 접점 near -> far 순서로 반환
        const float2 hits = solveSphereIntersectionRoots(radialDot, c, sqrt(det));

        // start부터 점진적으로 segment를 나누며 진행하기 때문에 near를 먼저 검사후 내보냄
        if (hits.x > startPos + margin && hits.x < endPos - margin)
            return hits.x;
        if (hits.y > startPos + margin && hits.y < endPos - margin)
            return hits.y;
    }

    // 3순위 : absortionLayer 검사 후 접점 near -> far 순서로 반환
    // peak - lowerWidth  // 흡수가 시작되는 아래 경계
    // peak               // 흡수 밀도가 최대인 위치
    // peak + upperWidth  // 흡수가 끝나는 위 경계
    [unroll]
    for (uint layer = 0u; layer < DK_ATMOSPHERE_ABSORPTION_LAYER_COUNT; ++layer)
    {
        if (all(atmosphereAbsorptionExtinction(layer) <= 0.0f))
            continue;

        GPUASSERT(_absorptionLayers[layer]._peakRadius >= 0);
        const float peak = _absorptionLayers[layer]._peakRadius;
        GPUASSERT(peak - _absorptionLayers[layer]._lowerWidth >= 0);
        const float radii[3] = { peak - _absorptionLayers[layer]._lowerWidth, peak, peak + _absorptionLayers[layer]._upperWidth };
        [unroll]
        for (uint boundary = 0u; boundary < 3u; ++boundary)
        {
            const float2 hits = atmosphereAbsorptionSphereHits(heightAtReference, radialDot, radii[boundary]);
            if (hits.x > startPos + margin && hits.x < endPos - margin)
                return hits.x;
            if (hits.y > startPos + margin && hits.y < endPos - margin)
                return hits.y;
        }
    }

    return -1.0f;
}

struct AtmosphereOpticalDepth
{
    float4 value;
    uint limitReached;
};

// 광선을 따라 pathLength만큼 진행하며 레일리·미·흡수층별 밀도를 거리에 대해 적분한다.
// 밀도 변화 지점과 적분 오차를 기준으로 구간을 세분화한다.
// 추가 분할이 필요하지만 분할 한계에 도달하면 limitReached를 설정한다.
AtmosphereOpticalDepth integrateAtmosphereOpticalDepth(float heightAtReference, float radialDot, float pathLength)
{
    AtmosphereOpticalDepth result;
    result.value = 0.0f;
    result.limitReached = 0u;

    if (pathLength <= 0.0f)
        return result;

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

#if 0
            // split 양 구간의 중점의 Density 합
            const float split = geometrySplit >= 0.0f ? geometrySplit : midPos;
            const float4 left = atmosphereDensity(atmosphereHeightOnRay(heightAtReference, radialDot, 0.5f * (startPos + split)))  * (split - startPos);
            const float4 right = atmosphereDensity(atmosphereHeightOnRay(heightAtReference, radialDot, 0.5f * (split + endPos))) * (endPos - split);
            const float4 fine = left + right;
            GPUASSERT(all(isfinite(fine)) && all(fine >= 0));

            const float4 opticalDepthError = abs(fine - midDensity) * betaMax;

            // 길이가 짧을수록 절대 허용 오차도 줄이고, opticalDepth의 값이 작을수록 절대 허용 오차도 줄인다. 즉, 값이 작을수록 오차도 엄격하게 적용한다.
            // 첫항: 구간 길이에 비례해 배분한 절대 허용 오차, 둘째 항: 적분값 크기에 비례하는 상대 허용 오차
            const float4 tolerance = 1e-5f * (length / pathLength) + _integrationRelativeTolerance * (fine * betaMax);
            const bool needsSplit = geometrySplit >= 0.0f || any(opticalDepthError > tolerance);
            // (_opticalDepthPointCount - seed - 1u) : 아직 시작하지 않은 sement 수
            // + 2u : 이번에 추가 될 left, right node 2개
            if (needsSplit && depth < _integrationMaxDepth && split > startPos && split < endPos && visitedNodes + remainStackCount + (_opticalDepthPointCount - seed - 1u) + 2u <= _opticalNodeBudget)
            {
                stack[remainStackCount++] = float3(split, endPos, depth + 1u);
                stack[remainStackCount++] = float3(startPos, split, depth + 1u);
            }
            else
            {
                result.value += fine;
                result.limitReached |= needsSplit ? 1u : 0u;
            }
#else
            if(geometrySplit >= 0.f)
            {
                if (depth < _integrationMaxDepth && visitedNodes + remainStackCount + (_opticalDepthPointCount - seed - 1u) + 2u <= _opticalNodeBudget)
                {
                    stack[remainStackCount++] = float3(geometrySplit, endPos, depth + 1u);
                    stack[remainStackCount++] = float3(startPos, geometrySplit, depth + 1u);
                }
                else
                {
                    result.value += midDensity;
                    result.limitReached |= 1u;
                }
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
                {
                    result.value += fine;
                    result.limitReached |= needsSplit ? 1u : 0u;
                }
            }
#endif
        }
    }

    return result;
}

// heightAtReference부터 rayDir방향으로 쏠 때 atmosphereRadius구를 벗어나는 path length룰 반환함
float atmosphereTopDistance(float heightAtReference, float radialDot)
{
    GPUASSERT(heightAtReference <= (_atmosphereRadius - _densityReferenceRadius));

    const float heightAtAtmosphere = heightAtReference - (_atmosphereRadius - _densityReferenceRadius); // (heightAtReference + _densityReferenceRadius) - _atmosphereRadius와 동치. 정밀도 때문에 -먼저 수행

    // 구하고자하는 건  방사방향² - _atmosphereRadius²이지만 float 정밀도 개선을 위해 다음과 같은 식을 사용
    const float c = heightAtAtmosphere * (2.0f * _atmosphereRadius + heightAtAtmosphere);
    // abs(radialDot)은 기하적으로 보면 heightAtReference(점 p)에서 dir방향의 선분에 행성중심에서 수선을 발을 내려 만든 직각삼각형의 밑변 길이가 된다
    // 이때 root의 기하적 의미는 수선의 발을 내린 점에서 선분이 구에 접하는 두 점부터 수선의 발 점까지 거리이다.
    GPUASSERT(radialDot * radialDot - c >= 0);
    const float exitDistance = solveSphereIntersectionRoots(radialDot, c, sqrt(radialDot * radialDot - c)).y;
    GPUASSERT(exitDistance >= 0);
    return exitDistance;
}

// heightAtReference에서 방사방향과 transtionRadius구의 접선이 이루는 각도 theta의 cos값을 반환
float atmosphereHorizonCosine(float heightAtReference)
{
    const float heightAtTransition = heightAtReference - atmosphereTransitionHeight();
    const float heightAtCentre = _densityTransitionRadius + heightAtTransition;

    GPUASSERT(heightAtCentre > 1e-10f); // height는 항상 transitionRadius보다 위에 있음을 보장
    GPUASSERT(heightAtTransition >= 0);

    // 아래는 cos(theta) = root(heightAtCentre² - transitionRadius²) / heightAtCentre와 동치
    // 단, float 정밀도 때문에 heightAtCentre² - transitionRadius²를 heightAtTransition * (2 * transitionRadius + heightAtTransition)으로 계산한다
    // height가 항상 transitionRadius보다 위에 있기 때문에 맨 앞에 -를 곱해주어야함
    return -sqrt(heightAtTransition * (2.0f * _densityTransitionRadius + heightAtTransition)) / heightAtCentre;
}

// heightAtReference에서 태양 방향으로 _atmosphereRadius까지의 ‘성분별 밀도 적분값’을 반환. LUT를 직접 사용하지만 LUT사용불가면 직접적분값을 반환
AtmosphereOpticalDepth atmosphereSunOpticalDepthOutsideTransitionRadius(float heightAtReference, float radialDot, float pathLength, bool allowReference = true)
{
    if (pathLength <= 0.0f)
    {
        AtmosphereOpticalDepth empty;
        empty.value = 0.0f;
        empty.limitReached = 0u;
        return empty;
    }

    GPUASSERT(heightAtReference >= atmosphereTransitionHeight() && heightAtReference <= _atmosphereRadius - _densityReferenceRadius);
#if !defined(ATMOSPHERE_FORCE_LUT)
    if (atmosphereUsesLut(allowReference) == false || heightAtReference < atmosphereTransitionHeight() || heightAtReference > _atmosphereRadius - _densityReferenceRadius)
    {
        GPUASSERT(heightAtReference <= (_atmosphereRadius - _densityReferenceRadius), float4(heightAtReference, atmosphereTransitionHeight(), _atmosphereRadius - _densityReferenceRadius, allowReference ? 1 : 0));
        return integrateAtmosphereOpticalDepth(heightAtReference, radialDot, pathLength);
    }
#endif

    const float radius = _densityReferenceRadius + heightAtReference;
    GPUASSERT(isfinite(radius) && radius >= 1e-10f, float4(radius, heightAtReference, _densityReferenceRadius, radialDot));
    GPUASSERT(abs(radialDot) <= radius, float4(radialDot, _densityReferenceRadius, heightAtReference, radialDot / radius));
    const float mu = clamp(radialDot / radius, -1, 1); // radialDot은 radius * cos이므로, 정밀도 문제로 clamp처리
    // LUT 생성 시 사용한 제곱 간격을 역변환한다.
    const float horizon = atmosphereHorizonCosine(heightAtReference);
    GPUASSERT(abs(horizon) < 1);    // horizon이 -1이면 0으로 나눗셈이 되므로 0도 예외해야함
    const float s = mu >= horizon ? sqrt(saturate((mu - horizon) / (1.0f - horizon))) : -sqrt(saturate((horizon - mu) / (1.0f + horizon)));
    GPUASSERT(_atmosphereRadius - _densityTransitionRadius > 0);    // 0이면 zero-divice이므로 예외해야함
    const float2 uv = float2(0.5f * (s + 1.0f), sqrt(saturate((heightAtReference - atmosphereTransitionHeight()) / (_atmosphereRadius - _densityTransitionRadius))));
    const float2 texel = uv * float2(ATMOSPHERE_LUT_WIDTH - 1u, ATMOSPHERE_LUT_HEIGHT - 1u);
    const uint2 p0 = uint2(texel);
    const uint2 p1 = min(p0 + 1u, uint2(ATMOSPHERE_LUT_WIDTH - 1u, ATMOSPHERE_LUT_HEIGHT - 1u));
    const float2 blend = frac(texel);

    const Texture2D<float4> lut = getTexture(_transmittanceLutIndex);
    // TODO: 직접 clamp sampler를 수행. 추후에 clamp sampler롤 바인딩하고 sampling하는 것 고려
    const float4 a = lut.Load(int3(p0, 0));
    const float4 b = lut.Load(int3(p1.x, p0.y, 0));
    const float4 c = lut.Load(int3(p0.x, p1.y, 0));
    const float4 d = lut.Load(int3(p1, 0));

    AtmosphereOpticalDepth result;
    result.value = lerp(lerp(a, b, blend.x), lerp(c, d, blend.x), blend.y);
    GPUASSERT(all(result.value >= 0));

    const int2 flags = int2(0, ATMOSPHERE_LUT_HEIGHT);
    const float f0 = lut.Load(int3(int2(p0) + flags, 0)).x;
    const float f1 = lut.Load(int3(int2(p1.x, p0.y) + flags, 0)).x;
    const float f2 = lut.Load(int3(int2(p0.x, p1.y) + flags, 0)).x;
    const float f3 = lut.Load(int3(int2(p1) + flags, 0)).x;
    result.limitReached = max(max(f0, f1), max(f2, f3)) > 0.0f ? 1u : 0u;
    return result;
}

float atmosphereAbsorptionGauss(float height, float radialDot, float a, float b, uint layer)
{
    if (b <= a)
        return 0.0f;
    const float nodes[4] = { -0.8611363116f, -0.3399810436f, 0.3399810436f, 0.8611363116f };
    const float weights[4] = { 0.3478548451f, 0.6521451549f, 0.6521451549f, 0.3478548451f };
    const float middle = 0.5f * (a + b), halfWidth = 0.5f * (b - a);
    float sum = 0.0f;
    [unroll] for (uint i = 0u; i < 4u; ++i)
        sum += weights[i] * atmosphereAbsorptionDensity(atmosphereHeightOnRay(height, radialDot, middle + halfWidth * nodes[i]), layer);
    return max(sum * halfWidth, 0.0f);
}
float atmosphereAbsorptionShell(float height, float radialDot, float length, float innerRadius, float outerRadius, uint layer)
{
    if (outerRadius <= innerRadius || outerRadius <= 0.0f)
        return 0.0f;
    const float2 outer = atmosphereAbsorptionSphereHits(height, radialDot, outerRadius);
    const float a = max(outer.x, 0.0f), b = min(outer.y, length);
    if (b <= a)
        return 0.0f;
    const float2 inner = atmosphereAbsorptionSphereHits(height, radialDot, innerRadius);
    const float leftEnd = min(b, max(a, inner.x));
    const float rightStart = max(a, min(b, inner.y));
    if (inner.y > a && inner.x < b)
        return atmosphereAbsorptionGauss(height, radialDot, a, leftEnd, layer)
             + atmosphereAbsorptionGauss(height, radialDot, rightStart, b, layer);
    // Split at closest approach so a central ray has no unresolved absolute-value corner.
    const float middle = clamp(-radialDot, a, b);
    return atmosphereAbsorptionGauss(height, radialDot, a, middle, layer)
         + atmosphereAbsorptionGauss(height, radialDot, middle, b, layer);
}

// TransitionRadius Core 내부 밀도 모델의 해석적 적분
float2 atmosphereInteriorOpticalDepth(float heightAtTransition, float radialDot, float pathLength)
{
    GPUASSERT(_densityTransitionRadius > 1e-6f);
    const float c = heightAtTransition * (2.0f * _densityTransitionRadius + heightAtTransition);
    const float meanCompression = max(-(c + radialDot * pathLength + pathLength * pathLength / 3.0f) / (2.0f * _densityTransitionRadius), 0.0f);
    return atmosphereExponentialDensity(atmosphereTransitionHeight()) * pathLength * (1.0f + meanCompression / max(float2(_rayleighHeight, _mieHeight), 1e-6f));
}
// 흡수층 구간을 나누고 Gauss 수치 적분
float2 atmosphereInteriorAbsorptionDepth(float heightAtReference, float radialDot, float length)
{
    float2 result = 0.0f;
    [unroll]
    for (uint layer = 0u; layer < DK_ATMOSPHERE_ABSORPTION_LAYER_COUNT; ++layer)
    {
        if (any(atmosphereAbsorptionExtinction(layer) > 0.0f) == false)
            continue;

        const float peak = max(_absorptionLayers[layer]._peakRadius, 0.0f);
        result[layer] = atmosphereAbsorptionShell(heightAtReference, radialDot, length, max(peak - _absorptionLayers[layer]._lowerWidth, 0.0f), peak, layer)
            + atmosphereAbsorptionShell(heightAtReference, radialDot, length, peak, peak + max(_absorptionLayers[layer]._upperWidth, 0.0f), layer);
    }
    return result;
}
// heightAtReference에서 태양 방향으로 나아가는 경로의 성분별 밀도 적분값을 반환
AtmosphereOpticalDepth atmosphereSunOpticalDepth(float heightAtReference, float radialDot, float pathLength, bool allowReference = true)
{
    // TransitionRadius 밖일 때
    if (heightAtReference >= atmosphereTransitionHeight() || pathLength <= 0.0f)
        return atmosphereSunOpticalDepthOutsideTransitionRadius(heightAtReference, radialDot, pathLength, allowReference);

    // TransitionRadius 안일 때, TransitionRadius Core와의 접점을 찾아서 Density 계산
    const float heightAtTransition = heightAtReference - atmosphereTransitionHeight();
    const float c = heightAtTransition * (2.0f * _densityTransitionRadius + heightAtTransition);
    GPUASSERT(radialDot * radialDot - c >= 0);
    const float root = clamp(sqrt(radialDot * radialDot - c), -(_densityTransitionRadius + heightAtTransition), _densityTransitionRadius + heightAtTransition); // root == sunRadialDot과 같아짐. radialDot은 무조건 height보다 작아야함
    float exitDistance;
    if (radialDot >= 0.0f)
    {
        const float denominator = root + radialDot;
        GPUASSERT(isfinite(denominator) && denominator > 0.0f, float4(root, radialDot, c, heightAtTransition));
        exitDistance = -c / denominator;
    }
    else
    {
        exitDistance = root - radialDot;
    }
    GPUASSERT(isfinite(exitDistance) && exitDistance >= 0.0f, float4(exitDistance, root, radialDot, c));

    const float coreLength = min(exitDistance, pathLength); // pathLength가 TransitionRadius Core 안에서 끝나는 경우 pathLength를 보내줘야하니 min연산
    AtmosphereOpticalDepth result;
    result.value = float4(atmosphereInteriorOpticalDepth(heightAtTransition, radialDot, coreLength), atmosphereInteriorAbsorptionDepth(heightAtReference, radialDot, coreLength));
    result.limitReached = 0u;

    // Core 바깥으로 이어지는 구간이 있으면 더함
    if (coreLength < pathLength)
    {
        GPUASSERT(root >= 0);
        GPUASSERT(root <= _densityTransitionRadius, float4(root, _densityTransitionRadius, allowReference ? 1 : 0, 0));
        const AtmosphereOpticalDepth outer = atmosphereSunOpticalDepthOutsideTransitionRadius(atmosphereTransitionHeight(), root, pathLength - coreLength, allowReference);
        result.value += outer.value;
        result.limitReached = outer.limitReached;
    }

    return result;
}

// cameraRelativePosition에서 sunDir방향으로의 투과율을 구함 (LUT 사용)
float3 getSunTransmittance(float3 cameraRelativePosition, float3 sunDir)
{
    if (_scatteringScale <= 0.0f)
        return float3(1, 1, 1);

    const float2 hit = raySphere(_planetCentre, _atmosphereRadius, cameraRelativePosition, sunDir);
    if (hit.y <= 0.0f)
        return float3(1, 1, 1);

    const float3 origin = cameraRelativePosition + sunDir * hit.x;
    // hit.x > 0은 대기밖에 cameraRelativePosition이 있으므로 heightAtReference가 대기의 높이임
    const float heightAtReference = hit.x > 0.0f ? _atmosphereRadius - _densityReferenceRadius : atmosphereHeight(origin);
    GPUASSERT(heightAtReference <= (_atmosphereRadius - _densityReferenceRadius), float4(heightAtReference, atmosphereTransitionHeight(), _atmosphereRadius - _densityReferenceRadius, 0));
    const float sunRadialProjection = atmosphereRadialProjection(origin, sunDir, heightAtReference);
    const AtmosphereOpticalDepth optical = atmosphereSunOpticalDepth(heightAtReference, sunRadialProjection, hit.y);
    return exp(-atmosphereOpticalExtinction(optical.value));
}

// 2.3283064365386963e-10: 1 / 2³²입니다. 0~1 값 반환
// 의도: 연속된 샘플이 한쪽 각도에 몰리지 않도록 합니다. 난수를 매번 생성하는 방식은 아닙니다.
float radicalInverse(uint bits)
{
    return float(reversebits(bits)) * 2.3283064365386963e-10f;
}

#endif
