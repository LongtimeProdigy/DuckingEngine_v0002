#ifndef GBUFFER_LIGHTING_HLSL
#define GBUFFER_LIGHTING_HLSL

#include "PostProcessCommon.hlsl"
#include "Atmosphere/AtmosphereTransmittance.hlsl"
#include "Atmosphere/AtmosphereClouds.hlsl"
#include "GBufferCommon.hlsl"
#include "Atmosphere/AtmosphereSkyLighting.hlsl"
#include "ShadowCascades.hlsl"
#include "Canopy.hlsl"
#include "CommonMathConstant.hlsl"

cbuffer GBufferConstants : register(b2)
{
    uint _baseColorIndex;
    uint _normalRoughnessIndex;
    uint _materialIndex;
    uint _depthIndex;
    uint _ambientOcclusionIndex;
    uint _foliageTransmissionEnabled;
};

// 균일한 환경광이 거칠기·시선각에 따라 정반사로 돌아오는 비율(프레넬과 미세면 가림을 적분한 split-sum 근사)을 반환한다
float3 environmentSpecularReflectance(float3 F0, float roughness, float NoV)
{
    // 아래 상수는 사전 적분한 환경 BRDF에 Karis의 해석적 근사식을 맞춘 계수라 고정값이다
    const float4 fit = roughness * float4(-1.0f, -0.0275f, -0.572f, 0.022f) + float4(1.0f, 0.0425f, 1.04f, -0.04f);
    const float grazing = min(fit.x * fit.x, exp2(-9.28f * NoV)) * fit.x + fit.y;
    const float2 scaleBias = float2(-1.04f, 1.04f) * grazing + fit.zw;
    return F0 * scaleBias.x + scaleBias.y;
}

// 잎을 뚫고 나온 빛의 색을 반환한다. 잎 속 색소가 푸른빛을 거의 흡수해 표면 반사색보다 진한 황록색이 된다.
float3 leafTransmittedColor(float3 baseColor)
{
    const float peak = max(max(baseColor.r, baseColor.g), max(baseColor.b, 1e-4f));
    // 지수는 활엽수 잎의 투과 스펙트럼처럼 붉은빛은 조금 늘고 푸른빛은 크게 주는 비율에 맞춘 고정값이다.
    return peak * pow(baseColor / peak, float3(0.9f, 1.0f, 2.2f));
}

// 주변 픽셀의 차폐를 깊이가 비슷한 것끼리 4x4로 평균해, 가려지지 않은 비율(0~1)을 반환한다.
float resolveAmbientOcclusion(int2 pixel, float viewZ)
{
    const Texture2D<float4> source = getTexture(_ambientOcclusionIndex);
    float visibility = 0.0f;
    float totalWeight = 0.0f;
    [unroll]
    for (int y = -2; y < 2; ++y)
    {
        [unroll]
        for (int x = -2; x < 2; ++x)
        {
            const float2 neighbor = source.Load(int3(clamp(pixel + int2(x, y), int2(0, 0), int2(_resolution) - 1), 0)).xy;
            const float weight = saturate(1.0f - abs(neighbor.y - viewZ) / (0.02f * viewZ + 0.05f)) + 1e-4f;
            visibility += neighbor.x * weight;
            totalWeight += weight;
        }
    }
    return lerp(1.0f, visibility / totalWeight, _ambientOcclusionStrength);
}

// 태양 원반 이외의 하늘 환경광. canopyRadiance는 하늘을 가린 수관이 대신 내보내는 휘도다.
float3 atmosphereSkyAmbient(float3 N, float3 V, float3 baseColor, float metallic, float roughness, float ao, float foliageTransmission, CanopySkyVisibility skyVisibility, float3 canopyRadiance)
{
    if (_skyLightingStrength <= 0.0f)
        return 0.0f;

    const float NoV = saturate(abs(dot(N, V)));    // 양면 잎의 뒷면은 법선이 카메라 반대쪽이라 부호를 버려야 스침각으로 취급되지 않는다
    const float3 F0 = lerp(float3(0.04f, 0.04f, 0.04f), baseColor, metallic);
    const float3 specularReflectance = environmentSpecularReflectance(F0, roughness, NoV);
    const float3 irradiance = lerp(PI * canopyRadiance, sampleSkyBand(_skyFilteredIndex, N, SKY_DIFFUSE_BAND), skyVisibility._normal);
    float3 diffuse = baseColor * irradiance;
    if (foliageTransmission > 0.0f)
    {
        const float3 backIrradiance = lerp(PI * canopyRadiance, sampleSkyBand(_skyFilteredIndex, -N, SKY_DIFFUSE_BAND), skyVisibility._backNormal);
        diffuse = lerp(diffuse, leafTransmittedColor(baseColor) * backIrradiance, foliageTransmission);
    }
    // 밝은 표면은 틈 안에서 빛이 여러 번 튀어 덜 어둡다(Jimenez 2016의 다중 반사 근사식 계수).
    const float3 diffuseOcclusion = max(ao, ((ao * (2.0404f * baseColor - 0.3324f) + (-4.7951f * baseColor + 0.6417f)) * ao + (2.7552f * baseColor + 0.6903f)) * ao);
    // 틈에서는 반사 방향의 하늘도 가려진다. 거칠수록 확산광과 같은 비율에 가까워진다(Lagarde 2014).
    const float specularOcclusion = saturate(pow(NoV + ao, exp2(-16.0f * roughness - 1.0f)) - 1.0f + ao);

    const float level = saturate(roughness) * float(SKY_SPECULAR_BAND_COUNT - 1u);
    const uint band0 = uint(level), band1 = min(band0 + 1u, SKY_SPECULAR_BAND_COUNT - 1u);
    const float3 R = reflect(-V, N);
    const float3 skyReflection = lerp(sampleSkyBand(_skyFilteredIndex, R, band0), sampleSkyBand(_skyFilteredIndex, R, band1), frac(level));    // 정반사 환경광
    const float3 reflection = lerp(canopyRadiance, skyReflection, skyVisibility._reflection);
    return ((1.0f - specularReflectance) * (1.0f - metallic) * diffuse * diffuseOcclusion / PI + specularReflectance * reflection * specularOcclusion) * _skyLightingStrength;
}

float4 PSMain(VS_OUTPUT input) : SV_Target
{
    const int3 pixel = int3(input.position.xy, 0);
    const float4 base = getTexture(_baseColorIndex).Load(pixel);
    if (base.a == 0) 
        return float4(0, 0, 0, 1);

    const float4 material = getTexture(_materialIndex).Load(pixel);
    if (material.z > 0.5f) 
        return float4(base.rgb, 1);
        
    const float4 nr = getTexture(_normalRoughnessIndex).Load(pixel);
    const float depth = getTexture(_depthIndex).Load(pixel).x;
    const float viewZ = _cameraProjectionMatrix._43 / (depth - _cameraProjectionMatrix._33);
    const float2 ndc = input.position.xy / float2(_resolution) * float2(2, -2) + float2(-1, 1);
    const float3 viewPosition = float3(ndc.x / _cameraProjectionMatrix._11, ndc.y / _cameraProjectionMatrix._22, 1) * viewZ;
    const float3 cameraRelativePosition = mul(float4(viewPosition, 0), _cameraWorldMatrix).xyz;
    const float3 N = safeNormal(nr.xyz);                        // 표면 바깥쪽을 향하는 법선
    const float3 V = safeNormal(-cameraRelativePosition);       // 표면→카메라
    const float3 L = atmosphereSunDirection();                 // 표면→태양
    const float3 H = safeNormal(V + L);                         // V와 L 사이의 중간 방향
    const float signedNoL = dot(N, L);
    const float NoL = saturate(signedNoL);                      // 태양빛이 표면을 얼마나 정면으로 비추는지
    const float NoV = max(saturate(dot(N, V)), 0.001f);
    const float NoH = saturate(dot(N, H));
    const float VoH = saturate(dot(V, H));
    const float metallic = material.x;
    const float roughness = nr.w;
    const float a2 = pow(roughness, 4);
    const float d = NoH * NoH * (a2 - 1) + 1;
    const float D = a2 / max(PI * d * d, 1e-7f);                // 원하는 방향으로 기울어진 미세면이 얼마나 있는가
    const float k = (roughness + 1) * (roughness + 1) / 8;
    const float G = NoV / (NoV * (1 - k) + k) * NoL / (NoL * (1 - k) + k);  // 미세면들이 서로 가리는 정도
    const float3 F0 = lerp(float3(0.04f, 0.04f, 0.04f), base.rgb, metallic);    // 비금속에서는 정면 반사율을 약 4%로 설정, 금속에서는 baseColor를 반사색으로 사용
    // 잎 카드는 제각각 기운 잎의 묶음이라 스침각에서도 거울처럼 밝아지지 않는다. 굴절률 1.5인 면을 모든 방향에서 평균한 반사율 0.09를 상한으로 고정한다.
    const float grazingReflectance = material.w > 0.0f ? 0.09f : 1.0f;
    const float3 F = F0 + (grazingReflectance - F0) * pow(1 - VoH, 5);           // 미세면에서 반사되는 비율, 비스듬한 각도에서는 반사율이 커짐 (프레넬)
    const float3 specular = D * G * F / max(4 * NoV * NoL, 0.001f); // 입사광을 카메라 방향으로 얼마나 반사하는지 나타내는 BRDF 값 (빛의 양이 아님!)
    const float foliageTransmission = _foliageTransmissionEnabled != 0u ? material.w : 0.0f;
    const float3 sunTransmittance = getSunTransmittance(cameraRelativePosition, L);
    const float cloudTransmittance = _cloudShadowEnabled != 0u ? sampleCloudSunTransmittance(cameraRelativePosition, atmosphereHeight(cameraRelativePosition), L) : 1.0f;
    const float3 sunIrradiance = atmosphereSunIrradiance() * sunTransmittance * cloudTransmittance;
    const CanopySkyVisibility skyVisibility = evaluateCanopySkyVisibility(getViewPosition() + cameraRelativePosition, N, reflect(-V, N));
    // 하늘을 가린 쪽에서 대신 들어오는 빛의 비율. 잎은 활엽수 잎의 반사율과 투과율의 합(0.12, 0.20, 0.06)에 빛을 직접 받는 비율 1/2을 곱했고,
    // 바닥은 낙엽의 반사율(0.23, 0.20, 0.13)에 햇빛이 닿는 비율 0.3을 곱했다. 간접광을 따로 계산하지 않아 고정값으로 둔다.
    const float3 leafScattering = float3(0.06f, 0.10f, 0.03f);
    const float3 forestFloorBounce = float3(0.07f, 0.06f, 0.04f);
    const float3 canopyScattering = (leafScattering + forestFloorBounce) * _canopyScatteringStrength;
    const float3 canopyRadiance = canopyScattering / PI * (sunIrradiance * saturate(L.y) + sampleSkyBand(_skyFilteredIndex, float3(0.0f, 1.0f, 0.0f), SKY_DIFFUSE_BAND));
    const float ao = min(material.y, resolveAmbientOcclusion(pixel.xy, viewZ));
    const float3 ambient = atmosphereSkyAmbient(N, V, base.rgb, metallic, roughness, ao, foliageTransmission, skyVisibility, canopyRadiance);
    const float transmittedNoL = saturate(-signedNoL) * foliageTransmission;
    if (NoL + transmittedNoL <= 0.0f || _sunIrradiance <= 0.0f)
        return float4(ambient, 1);

    const float3 diffuse = (1 - metallic) * base.rgb / PI;
    const float3 reflected = ((1 - F) * diffuse * (1 - foliageTransmission) + specular) * NoL;
    const float3 transmitted = (1 - F0) * (1 - metallic) * leafTransmittedColor(base.rgb) / PI * transmittedNoL;
    const float3 lightFacingNormal = signedNoL >= 0.0f ? N : -N;
    const float visibility = evaluateSurfaceSunVisibility(cameraRelativePosition, lightFacingNormal, true);
    return float4(ambient + (reflected + transmitted) * sunIrradiance * visibility, 1);
}
#endif
