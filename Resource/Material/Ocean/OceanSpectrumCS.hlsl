#ifndef OCEAN_SPECTRUM_CS_HLSL
#define OCEAN_SPECTRUM_CS_HLSL

#include "CommonMathConstant.hlsl"
#include "CommonTexture.hlsl"
#include "GridHash.hlsl"
#include "Ocean/OceanCommon.hlsl"

#define WindDependency (0.07)

float2 oceanWaveVector(uint2 texel)
{
    const int2 centeredTexel = int2(texel) - int(DK_OCEAN_FFT_SIZE / 2u);
    return float2(centeredTexel) * (PI2 / DK_OCEAN_TILE_LENGTH_METERS);
}

// 필립스 스펙트럼의 결과값 P(k)는 특정 파수(주파수) k를 가진 파동이 어느 정도의 에너지 밀도를 가지는지를 나타냅니다.
float Phillips(float2 k)
{
    ///////////////////////////////////////////////////////////// 기본 Phillips 공식
    const float kLen = length(k);
    if (kLen < FLOAT_EPSILON)
        return 0.0;

    const float k2 = kLen * kLen;

    /*  오웬 필립스의 차원 분석에 의해 유도된 항입니다.
    *   파동이 에너지를 더 이상 흡수하지 못하고 부서지는 '포화 상태'에서, 에너지는 파수 k의 4제곱에 반비례하여 줄어듭니다.
    *   즉, 긴 파장(작은 k)에 압도적인 에너지가 쏠리게 합니다.
    */
    const float k4 = k2 * k2;

    const float2 kNorm = k / kLen;
    const float kw = dot(kNorm, normalize(_windDir));

    /*  exp(-1/(kL)^2) (차단 항): L은 풍속에 의해 결정되는 최대 파장입니다.
    *   k가 매우 작아지면(파장이 L보다 커지면) 이 지수 항이 0으로 급격히 수렴하여, 물리적으로 존재할 수 없는 무한한 크기의 파도를 제거합니다.
    */
    const float resistance = exp(-1.0 / (k2 * _L * _L));
    float P = _A * (resistance / k4);

    ///////////////////////////////////////////////////////////// 바람 방향으로 강화
    // 바람 반대 방향 일 때 에너지를 WindDependency%만큼으로 줄여 파도를 억제
    if (kw < 0.0)
        P *= WindDependency;

    // 바람 방향의 파도가 강해지게함. 단 kw * kw는 항상 양수라서 반대방향의 파도도 강해지는 현상이 있어서 바로 위에서 에너지의 %를 극단적으로 줄임
    P *= (kw * kw);

    ///////////////////////////////////////////////////////////// 단파장 억제 (High-frequency damping)
    /*  수치 해석적으로 아주 작은 k 값들은 화면에서 "지직거리는" 에러(Aliasing)처럼 보일 수 있습니다.
    *   격자가 표현하지 못하는 파장만 줄이도록 감쇠 길이 l을 텍셀 간격의 절반으로 둡니다.
    */
    const float l = 0.5 * float(DK_OCEAN_TILE_LENGTH_METERS) / float(DK_OCEAN_FFT_SIZE);
    P *= exp(-k2 * l * l);

    return P;
}

[numthreads(8,8,1)]
void CSInitialize(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= DK_OCEAN_FFT_SIZE || id.y >= DK_OCEAN_FFT_SIZE || id.z != 0)
        return;

    const float2 k = oceanWaveVector(id.xy);

    const float P = Phillips(k); // P값은 어떤 주파수 k가 여러 요인(wind 등)에 의해 계산된 통계적으로 가질 수 있는 평균적인 에너지 밀도
    // sin 해시는 인자가 커지면 GPU에서 규칙성이 생겨 동심원 무늬가 보이므로 정수 해시를 쓴다. 두 번째 좌표는 격자 밖으로 밀어 다른 텍셀의 난수와 겹치지 않게 한다.
    const uint2 hash = uint2(HashGridCell(int2(id.xy)), HashGridCell(int2(id.xy) + int(DK_OCEAN_FFT_SIZE)));
    const float2 uniformRandom = max(float2(FLOAT_EPSILON, FLOAT_EPSILON), float2(hash >> 8) / 16777216.0);
    // Box–Muller 변환으로 두 균등 난수를 파동의 초기 진폭에 사용할 정규 난수로 바꾼다.
    const float gaussianRadius = sqrt(-2.0 * log(uniformRandom.x));
    const float gaussianAngle = PI2 * uniformRandom.y;
    const float2 gaussian = float2(gaussianRadius * cos(gaussianAngle), gaussianRadius * sin(gaussianAngle));

    // 최종 스펙트럼 값 계산
    /*  에너지(P)는 진폭(A)의 제곱에 비례하므로, 진폭을 얻기 위해 루트(sqrt)를 씌웁니다.
    *   복소수 에너지 분산을 위해 각 항에 0.5를 곱해야함
    *   주파수(k)가 가지는 평균 에너지 정도가 P라는 것이지 항상 그러면 패턴이 보이기 때문에 에너지를 랜덤으로 줄이기 위해 gaussian을 곱함
    *
    *   gaussian을 곱한 결과 복소수 a + bi가 나온다고 가정하면
    *   복소수 크기(root(a^2 + b^2))는 진폭을 여전히 나타낼 수 있음
    *   복소스 atan2(b, a)는 랜덤으로 생성된 결과이므로 랜덤한 주파수의 시작위치를 나타낼 수 있음
    *
    *   여기서 복소수(벡터)는 하나의 정현파를 나타내는데, 그 개념을 잘 이해 해야함
    *   복소평변에서 복소수가 회전할 때 허수값은 sin잔동을 띄며 실수값은 cos진동을 한다고 생각해야함
    *   그리고 두 sin, cos을 더하는 것이 하나의 정현파로 이는 하나의 축(허수 또는 실수)하나의 값이 파도의 높이를 의미하지 않는다는 뜻
    *   결국 복소수가 가지는 실수/허수 값 모두가 파도의 에너지이며 곧 파도의 높이기 때문에 어느 한쪽을 버리고 값을 취하면 안됨
    *   하나의 값만 취하게 되면 위에서 0.5를 곱했기 때문에 에너지의 보존이 아니게되니 매우 주의하길 바란다
    */
    const float amplitude = sqrt(P * 0.5);
    const float2 value = gaussian * amplitude;      // 복소평면에서 길이가 진폭, 각도가 랜덤한 시작위치를 나타내는 복소수(벡터)를 만듦. 이후 UpdateCS에서 해당 복소수(벡터)를 회전시키기 위해서 여기서 미리 복소수 형태로 변환함
    RWTexture2D<float4> H0 = getTextureRW(_h0UAV);
    H0[id.xy] = float4(value, 0, 0);
}

[numthreads(8,8,1)]
void CSUpdate(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= DK_OCEAN_FFT_SIZE || id.y >= DK_OCEAN_FFT_SIZE || id.z != 0)
        return;

    const int N = (int)DK_OCEAN_FFT_SIZE;
    const float2 k = oceanWaveVector(id.xy);
    const float kLen = length(k);

    // 분산 관계 (Deep Water 모드)
    /*  w는 유체역학의 선형 파동 이론에서 도출된 결과로 밑에서 오일러 공식으로 파동을 회전시킬때 각속도로 사용될 변수다.
    *   참고로 중력이 강할 수록 파도는 더 요동치려는 성향이 있다. -> 각속도가 빠르다.
    *   주파수가 빠르다(k 길이가 크다) -> 당연히 각속도도 빠르다
    */
    const float w = sqrt(_g * kLen);
    // 오일러 공식을 이용해서 복소평면에서 시간 변화량 계산 (아직 회전하는 게 아니고 quaternion같은 걸 구했다고 생각하면됨. 곱해지면 회전함)
    float sinwt, coswt;
    sincos(w * _timeForOcean, sinwt, coswt);

    Texture2D<float4> H0_Tex = getTexture(_h0SRV);
    const float2 h0 = H0_Tex[id.xy].xy;

    // 반대편 주파수 -k의 인덱스 계산 (N - id)
    const uint2 targetIdx = (uint2(N, N) - id.xy) % uint2(N, N);
    const float2 h0_minus_k = H0_Tex[targetIdx].xy;
    // -k 주파수의 켤레 복소수
    const float2 h0_minus_k_conj = float2(h0_minus_k.x, -h0_minus_k.y);

    const float2 exp_iwt = float2(coswt, sinwt);        // 구한 회전량을 복소수로 만들기, H0에 곱하면 복소평면에서 H0를 회전시킴
    const float2 exp_neg_iwt = float2(coswt, -sinwt);   // 구한 회전량을 반대로 회전시키는 복소수를 만듦

    // 최종 H(t) 계산: h0(k)*exp(iwt) + h0^*(-k)*exp(-iwt)
    // h0^*(-k)*exp(-iwt)는 IFFT수행할 -k 위치와 더해지는 때에 복소수가 사라지게 하기 위해서 더해줌 (에르미트 대칭을 맞춘다)
    // 여기서 에르미트 대칭을 하기 위해서 더하는 행위가 IFFT후 결과값의 에너지에 영향을 주지 않음은 증명해보면 알 수 있음
    // 또한, H_t의 값은 시간에 의한 파동의 위상 변화만 나타낼 뿐 아직 특정 위치에서의 파도 높이를 나타내는 건 아님
    // IFFT에서 특정 월드 위치값을 넣고(회전시켜) 파도의 높이 값을 가져올 수 있다
    const float2 h_t = ComplexMul(h0, exp_iwt) + ComplexMul(h0_minus_k_conj, exp_neg_iwt);

    RWTexture2D<float4> Ht = getTextureRW(_htUAV);
    // FFTButterflyCS는 radix-2 DIT라서 입력이 비트 반전 순서로 놓여야 결과가 정상 순서로 나온다.
    const uint2 bitReversedTexel = reversebits(id.xy) >> (32u - firstbithigh(DK_OCEAN_FFT_SIZE));
    Ht[bitReversedTexel] = float4(h_t, 0, 0);
}

#endif
