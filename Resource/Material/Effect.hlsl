#include "CommonRendering.hlsl"
#include "CommonTexture.hlsl"
#include "Terrain.hlsl"
#include "GridHash.hlsl"

#define DK_SHADER_EFFECT
#include "ShaderStructures.h"
#undef DK_SHADER_EFFECT

StructuredBuffer<EffectLayer> _effectLayers : register(t0);
StructuredBuffer<RibbonSample> _ribbonSamples : register(t1);

cbuffer EffectConstants : register(b2)
{
    float _positionWorldX;
    float _positionWorldY;
    float _positionWorldZ;
    float _ageRatio;
    uint _seed;
    uint _sceneDepthIndex;
    float _fadeStartRatio;
    float _directionWorldX;
    float _directionWorldY;
    float _directionWorldZ;
    uint _ribbonSampleIndex;
    uint _ribbonSampleCount;
};

struct EffectVertex
{
    float4 position : SV_POSITION;
    float2 local : TEXCOORD0;
    nointerpolation uint shape : TEXCOORD1;
    nointerpolation float3 radiance : COLOR0;
    nointerpolation float4 profile : TEXCOORD2;
    nointerpolation float3 highlight : TEXCOORD3;
    nointerpolation uint3 atlas : TEXCOORD4;
    nointerpolation float2 alphaRange : TEXCOORD5;
};

// 두 값 사이를 보간해 현재 크기나 입자별 속성값을 구한다.
float sampleRange(float2 range, float ratio)
{
    return lerp(range.x, range.y, ratio);
}

// 재생마다 달라지고 입자의 수명 동안 유지되는 난수 네 개를 반환한다.
float4 effectRandom(uint instanceIndex)
{
    const uint hash = HashGridCell(int2(instanceIndex, _seed));
    return float4(hash & 255u, (hash >> 8) & 255u, (hash >> 16) & 255u, hash >> 24) / 255.0f;
}

// 입자별 이동과 진행 방향을 반영한 뷰 공간 오프셋을 반환한다.
float2 particleOffset(EffectLayer layer, uint instanceIndex, float age, float2 corner, float viewDepth, out float3 radiance)
{
    const float4 random = effectRandom(instanceIndex);
    const float angle = PI2 * random.x;
    const float2 direction = float2(cos(angle), sin(angle));
    const float fade = saturate(1.0f - age / sampleRange(layer._lifetimeRatio, random.y));
    const float travel = sampleRange(layer._travelWorld, random.z) * (1.0f - exp2(-layer._drag * age));
    float2 offset = direction * (layer._startRadiusWorld + travel);
    offset.y -= layer._dropWorld * age * age;

    const float pixelSize = 2.0f * viewDepth / (_resolution.y * _cameraProjectionMatrix._22);
    const float halfWidth = max(layer._minHalfWidthPixels * pixelSize, sampleRange(layer._halfWidthWorld, random.w));
    const float stretch = smoothstep(0.0f, layer._stretchRatio, age) * fade;
    const float halfLength = halfWidth + sampleRange(layer._halfLengthWorld, random.z) * stretch;
    radiance = lerp(layer._endColor, layer._color, fade) * sampleRange(layer._intensity, random.w) * fade * fade;
    return offset + direction * corner.x * halfLength + float2(-direction.y, direction.x) * corner.y * halfWidth;
}

// 지면을 따라 퍼지거나 월드 좌표에서 떠오르는 빌보드의 투영 정점과 재생 정보를 반환한다.
EffectVertex billboardVertex(EffectLayer layer, uint instanceIndex, float age, float2 corner, float3 positionWorld, float fade)
{
    EffectVertex output = (EffectVertex)0;
    output.position = float4(0, 0, -1, 1);
    const float4 random = effectRandom(instanceIndex);
    const float life = age / sampleRange(layer._lifetimeRatio, random.y);
    if (life >= 1.0f)
        return output;

    const float angle = PI2 * random.x;
    const float travel = sampleRange(layer._travelWorld, random.z) * (1.0f - exp2(-layer._drag * life));
    positionWorld.xz += float2(cos(angle), sin(angle)) * (layer._startRadiusWorld + travel);
    if (layer._terrainAligned != 0)
    {
        const float2 relativeXZ = positionWorld.xz - TerrainCameraAnchorWorldXZ();
        if (TerrainAvailableRelative(relativeXZ) == false)
            return output;
        positionWorld.y = _terrainBaseWorldHeight + _terrainWorldHeightRange * SampleTerrainStreamRelative(relativeXZ).x;
    }
    positionWorld.y += sampleRange(layer._riseWorld, random.w) * life;
    float3 view = mul(positionWorld - getViewPosition(), (float3x3)_cameraWorldMatrixInv);
    const float spin = (2.0f * random.w - 1.0f) * layer._spinRadians * life;
    const float2 axis = float2(cos(spin), sin(spin));
    view.xy += axis * corner.x * sampleRange(layer._halfWidthWorld, life);
    view.xy += float2(-axis.y, axis.x) * corner.y * sampleRange(layer._halfHeightWorld, life);
    output.position = mul(float4(view, 1.0f), _cameraProjectionMatrix);
    output.local = corner;
    output.shape = layer._shape;
    output.radiance = layer._color;
    output.atlas = uint3(layer._textureIndex, layer._frameColumnCount, layer._frameRowCount);
    output.alphaRange = layer._alphaRange;
    const float opacity = layer._opacity * smoothstep(0.0f, layer._fadeInRatio, life) * (1.0f - smoothstep(_fadeStartRatio, 1.0f, life));
    output.profile = float4(life * (layer._frameColumnCount * layer._frameRowCount - 1u), opacity * fade, layer._depthFadeWorld, view.z);
    return output;
}

// 방향축 주변에 분포한 액적의 월드 궤적과 화면상 속도로 늘린 정점을 반환한다.
EffectVertex sprayVertex(EffectLayer layer, uint instanceIndex, float age, float2 corner, float3 positionWorld, float fade)
{
    EffectVertex output = (EffectVertex)0;
    output.position = float4(0, 0, -1, 1);
    const float4 random = effectRandom(instanceIndex);
    const float life = age / sampleRange(layer._lifetimeRatio, random.y);
    if (life >= 1.0f)
        return output;

    const float3 axis = float3(_directionWorldX, _directionWorldY, _directionWorldZ);
    const float3 reference = abs(axis.y) < 0.99f ? float3(0, 1, 0) : float3(1, 0, 0);
    const float3 tangent = normalize(cross(axis, reference));
    const float angle = PI2 * random.x;
    const float spread = layer._spreadRadians * sqrt(random.w);
    const float3 radial = tangent * cos(angle) + cross(axis, tangent) * sin(angle);
    const float3 direction = axis * cos(spread) + radial * sin(spread);
    const float distance = sampleRange(layer._travelWorld, random.z);
    const float drag = exp2(-layer._drag * age);
    const float3 drop = float3(0, layer._dropWorld, 0);
    positionWorld += direction * (layer._startRadiusWorld + distance * (1.0f - drag)) - drop * age * age;
    const float3 velocity = direction * (distance * layer._drag * log(2.0f) * drag) - 2.0f * drop * age;
    float3 view = mul(positionWorld - getViewPosition(), (float3x3)_cameraWorldMatrixInv);
    const float3 viewVelocity = mul(velocity, (float3x3)_cameraWorldMatrixInv);
    const float2 projected = viewVelocity.xy * view.z - view.xy * viewVelocity.z;
    const float2 along = length(projected) > FLOAT_EPSILON ? normalize(projected) : float2(1, 0);
    const float pixelSize = 2.0f * view.z / (_resolution.y * _cameraProjectionMatrix._22);
    const float width = max(layer._minHalfWidthPixels * pixelSize, sampleRange(layer._halfWidthWorld, random.y));
    const float halfLength = width + min(distance * (1.0f - drag), sampleRange(layer._halfLengthWorld, random.z) * drag * (1.0f - life));
    view.xy += along * corner.x * halfLength + float2(-along.y, along.x) * corner.y * width;
    output.position = mul(float4(view, 1.0f), _cameraProjectionMatrix);
    output.local = corner;
    output.shape = layer._shape;
    output.radiance = layer._color;
    output.profile.x = layer._opacity * fade * (1.0f - smoothstep(_fadeStartRatio, 1.0f, life));
    return output;
}

// 네 표본으로 가운데 두 점 사이의 Catmull-Rom 보간 위치를 반환한다.
float3 ribbonCurve(float3 a, float3 b, float3 c, float3 d, float t)
{
    const float3 startTangent = 0.5f * (c - a);
    const float3 endTangent = 0.5f * (d - b);
    return lerp(b, c, t * t * (3.0f - 2.0f * t)) + t * (1.0f - t) * lerp(startTangent, -endTangent, t);
}

// 두 경계의 월드 궤적을 보간해 꼬리로 갈수록 가늘어지는 리본 정점을 반환한다.
EffectVertex ribbonVertex(EffectLayer layer, uint instanceIndex, float2 corner)
{
    const uint segment = instanceIndex / DK_RIBBON_SUBDIVISION_COUNT;
    const uint index = _ribbonSampleIndex + segment;
    const RibbonSample a = _ribbonSamples[index - min(segment, 1u)];
    const RibbonSample b = _ribbonSamples[index];
    const RibbonSample c = _ribbonSamples[index + 1u];
    const RibbonSample d = _ribbonSamples[_ribbonSampleIndex + min(segment + 2u, _ribbonSampleCount - 1u)];
    const float2 uv = corner * 0.5f + 0.5f;
    const float t = (instanceIndex % DK_RIBBON_SUBDIVISION_COUNT + uv.x) / DK_RIBBON_SUBDIVISION_COUNT;
    const float3 inner = ribbonCurve(a._innerWorld, b._innerWorld, c._innerWorld, d._innerWorld, t);
    const float3 outer = ribbonCurve(a._outerWorld, b._outerWorld, c._outerWorld, d._outerWorld, t);
    const float age = lerp(b._ageRatio, c._ageRatio, t);
    const float taper = layer._taperRatio * saturate(age) * saturate(age);
    const float3 positionWorld = lerp(inner, outer, lerp(uv.y, 1.0f, taper));
    const float3 view = mul(positionWorld - getViewPosition(), (float3x3)_cameraWorldMatrixInv);
    EffectVertex output = (EffectVertex)0;
    output.position = mul(float4(view, 1.0f), _cameraProjectionMatrix);
    output.shape = layer._shape;
    output.local = float2(age, uv.y);
    output.radiance = layer._color;
    output.highlight = layer._endColor;
    output.profile = float4(layer._opacity, layer._edgeWidthRatio, layer._edgeIntensity, layer._power);
    return output;
}

// 리본 구간 또는 레이어의 누적 인스턴스 범위로 모양을 선택해 투영한다.
EffectVertex VSMain(float2 corner : POSITION, uint instanceIndex : SV_InstanceID)
{
    if (_ribbonSampleCount > 0u)
        return ribbonVertex(_effectLayers[0], instanceIndex, corner);
    uint layerIndex = 0;
    while (instanceIndex >= _effectLayers[layerIndex]._endInstanceIndex)
        ++layerIndex;
    const EffectLayer layer = _effectLayers[layerIndex];
    EffectVertex output = (EffectVertex)0;
    if (_ageRatio < layer._ageRange.x || _ageRatio >= layer._ageRange.y)
    {
        output.position = float4(0, 0, -1, 1);
        return output;
    }

    const float age = (_ageRatio - layer._ageRange.x) / (layer._ageRange.y - layer._ageRange.x);
    const float3 positionWorld = float3(_positionWorldX, _positionWorldY, _positionWorldZ);
    const float fade = 1.0f - smoothstep(_fadeStartRatio, 1.0f, _ageRatio);
    if (layer._shape == DK_EFFECT_BILLBOARD)
        return billboardVertex(layer, instanceIndex, age, corner, positionWorld, fade);
    if (layer._shape == DK_EFFECT_SPRAY)
        return sprayVertex(layer, instanceIndex, age, corner, positionWorld, fade);
    float3 view = mul(positionWorld - getViewPosition(), (float3x3)_cameraWorldMatrixInv);
    output.local = corner;
    output.shape = layer._shape;
    output.radiance = layer._color * layer._intensity.x;
    output.profile.xy = float2(layer._falloff, layer._power);
    if (layer._shape == DK_EFFECT_GLOW)
    {
        output.local *= layer._radiusWorld.x;
        output.profile.zw = float2(layer._fadeStartWorld, layer._radiusWorld.x);
        view.xy += output.local;
    }
    else if (layer._shape == DK_EFFECT_RING)
    {
        const float radius = sampleRange(layer._radiusWorld, age);
        const float halfWidth = sampleRange(layer._halfWidthWorld, age);
        // 가우시안 꼬리가 사각형 경계에서 보이지 않도록 반폭의 네 배까지 그린다.
        output.local *= radius + 4.0f * halfWidth;
        output.profile = float4(radius, halfWidth, layer._intensity.x, layer._power);
        output.highlight = float3(layer._highlightDirection, layer._highlightIntensity);
        output.radiance = layer._color;
        view.xy += output.local;
    }
    else if (layer._shape == DK_EFFECT_FLARE)
    {
        view.xy += corner * float2(layer._halfLengthWorld.x, layer._halfWidthWorld.x);
    }
    else
    {
        view.xy += particleOffset(layer, instanceIndex, age, corner, view.z, output.radiance);
    }
    output.radiance *= exp2(-layer._decay * age) * fade;
    output.position = mul(float4(view, 1.0f), _cameraProjectionMatrix);
    return output;
}

// 중심에서 멀어질수록 감소하는 발광 강도를 반환한다.
float glowIntensity(float2 local, float falloff, float power, float fadeStart, float radius)
{
    const float distance = length(local);
    return exp2(-falloff * pow(distance, power)) * (1.0f - smoothstep(fadeStart, radius, distance));
}

// 고리의 단면과 방향별 하이라이트를 합친 발광 강도를 반환한다.
float ringIntensity(float2 local, float radius, float halfWidth, float intensity, float power, float3 highlight)
{
    const float distance = length(local);
    const float edge = (distance - radius) / halfWidth;
    const float arc = saturate(dot(local, highlight.xy) / max(distance, FLOAT_EPSILON));
    return (intensity + highlight.z * pow(arc, power)) * exp2(-edge * edge);
}

// 광선의 길이와 폭 방향으로 감쇠하는 발광 강도를 반환한다.
float flareIntensity(float2 local, float falloff, float power)
{
    return exp2(-falloff * abs(local.y)) * pow(saturate(1.0f - abs(local.x)), power);
}

// 행 우선 플립북에서 한 프레임을 읽어 알파를 미리 곱한 색상을 반환한다.
float4 sampleBillboardFrame(uint3 atlas, uint frameIndex, float2 uv, float2 alphaRange)
{
    const uint2 cell = uint2(frameIndex % atlas.y, frameIndex / atlas.y);
    const float2 atlasUV = (cell + uv) / float2(atlas.yz);
    const float4 texel = getTexture(NonUniformResourceIndex(atlas.x)).SampleLevel(bilinearRepeatSampler, atlasUV, 0.0f);
    const float alpha = saturate((texel.a - alphaRange.x) / (alphaRange.y - alphaRange.x));
    return float4(texel.rgb * alpha, alpha);
}

// 인접 프레임을 보간하고 지형이나 물체와 맞닿는 부분을 흐린 반투명 색상을 반환한다.
float4 billboardColor(EffectVertex input, float depth)
{
    const float2 uv = input.local * float2(0.5f, -0.5f) + 0.5f;
    const uint frameIndex = uint(input.profile.x);
    const uint nextIndex = min(frameIndex + 1u, input.atlas.y * input.atlas.z - 1u);
    const float4 current = sampleBillboardFrame(input.atlas, frameIndex, uv, input.alphaRange);
    const float4 next = sampleBillboardFrame(input.atlas, nextIndex, uv, input.alphaRange);
    const float4 color = lerp(current, next, frac(input.profile.x));
    const float viewZ = _cameraProjectionMatrix._43 / max(depth - _cameraProjectionMatrix._33, FLOAT_EPSILON);
    const float depthFade = saturate((viewZ - input.profile.w) / input.profile.z);
    // 프레임 가장자리에서 인접 셀의 색이 섞이지 않도록 외곽을 부드럽게 지운다.
    const float edgeFade = 1.0f - smoothstep(0.78f, 1.0f, length(input.local));
    return color * float4(input.radiance, 1.0f) * (input.profile.y * depthFade * edgeFade);
}

// 진행 방향으로 둥글고 뒤로 가늘어지는 액적의 반투명 색상을 반환한다.
float4 sprayColor(EffectVertex input)
{
    const float2 local = float2(input.local.x, input.local.y / (0.70f + 0.30f * input.local.x));
    const float radius = length(local);
    const float feather = clamp(fwidth(radius), FLOAT_EPSILON, 1.0f);
    const float alpha = input.profile.x * (1.0f - smoothstep(1.0f - feather, 1.0f, radius));
    const float3 color = input.radiance * lerp(0.54f, 1.0f, saturate(radius));
    return float4(color * alpha, alpha);
}

// 표본의 나이와 폭 방향 거리에 따라 반투명 잔상과 바깥쪽의 가는 발광선을 합친 색상을 반환한다.
float4 ribbonColor(EffectVertex input)
{
    const float age = saturate(input.local.x);
    const float across = saturate(input.local.y);
    const float fade = 1.0f - smoothstep(_fadeStartRatio, 1.0f, age);
    const float3 color = lerp(input.radiance, input.highlight, age);
    const float4 profile = input.profile;
    const float edgeDistance = 1.0f - across;
    const float edgeWidth = max(profile.y, fwidth(across));
    const float edge = 1.0f - smoothstep(0.0f, edgeWidth, edgeDistance);
    // 바깥선에서 멀어질수록 간격이 벌어지는 가는 잔광을 더해 면의 균일한 밝기를 줄인다.
    const float band = sqrt(edgeDistance) / sqrt(profile.y);
    const float contrast = 1.0f - smoothstep(0.0f, 0.5f, fwidth(band));
    const float streaks = pow(saturate(0.5f + 0.5f * cos(PI2 * band)), 5.0f) * contrast;
    const float alpha = profile.x * pow(across, profile.w) * fade * (1.0f + 0.5f * streaks);
    return float4(color * (alpha + profile.z * edge * fade * fade), saturate(alpha));
}

// 역방향 깊이로 가려진 픽셀을 제외하고 반투명 색상 또는 알파가 0인 가산 발광량을 반환한다.
float4 PSMain(EffectVertex input) : SV_TARGET
{
    const float depth = getTexture(_sceneDepthIndex).Load(int3(input.position.xy, 0)).x;
    clip(input.position.z - depth);
    if (input.shape == DK_EFFECT_BILLBOARD)
        return billboardColor(input, depth);
    if (input.shape == DK_EFFECT_SPRAY)
        return sprayColor(input);
    if (input.shape == DK_EFFECT_RIBBON)
        return ribbonColor(input);
    const float4 profile = input.profile;
    float intensity;
    if (input.shape == DK_EFFECT_GLOW)
        intensity = glowIntensity(input.local, profile.x, profile.y, profile.z, profile.w);
    else if (input.shape == DK_EFFECT_RING)
        intensity = ringIntensity(input.local, profile.x, profile.y, profile.z, profile.w, input.highlight);
    else if (input.shape == DK_EFFECT_FLARE)
        intensity = flareIntensity(input.local, profile.x, profile.y);
    else
        intensity = exp2(-profile.x * dot(input.local, input.local));
    return float4(input.radiance * intensity, 0.0f);
}
