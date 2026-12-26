#ifndef __DEFINE_STATICMESHSTANDARD_HLSL__
#define __DEFINE_STATICMESHSTANDARD_HLSL__

#include "CommonTexture.hlsl"
#include "CommonRendering.hlsl"
#include "GBufferCommon.hlsl"
#include "Assert.hlsl"

#define DK_SHADER_STATIC_VERTEX
#include "ShaderStructures.h"
#undef DK_SHADER_STATIC_VERTEX

struct VS_OUTPUT
{
    float4 position : SV_POSITION;
    float4 _normal : NORMAL;
    float2 _uv : TEXCOORD0;
    float3 _worldOffset : TEXCOORD1;
    float3 _viewPosition : TEXCOORD2;
};

#define DK_SHADER_OBJECT
#include "ShaderStructures.h"
#undef DK_SHADER_OBJECT

#define DK_SHADER_INSTANCE
#include "ShaderStructures.h"
#undef DK_SHADER_INSTANCE

StructuredBuffer<StaticMeshInstance> _staticMeshInstances : register(t0);

cbuffer StaticMeshInstanceConstants : register(b3)
{
    uint _firstInstance;
    float _lodViewPositionX;
    float _lodViewPositionY;
    float _lodViewPositionZ;
    float _minimumViewDistance;
    float _maximumViewDistance;
}

cbuffer StaticMeshStandard : register(b2)
{
    TextureParameter _diffuseTexture;
    float _opacity;
    float _metallic;
    float _roughness;
    float _alphaCutoff;
    TextureParameter _normalTexture;
    TextureParameter _metallicRoughnessTexture;
    TextureParameter _occlusionTexture;
    float _normalScale;
    float _occlusionStrength;
    float _foliageTransmission;
}

VS_OUTPUT TransformStaticMeshVertex(StaticMeshVertex input, float4x4 worldMatrix)
{
    VS_OUTPUT output;
    output.position = float4(input._position, 1.0f);
    output._normal = float4(input._normal, 0.0f);
    output._uv = input._uv;
    output._worldOffset = mul(input._position, (float3x3)worldMatrix);

    output.position = mul(output.position, worldMatrix);
    output.position = mul(output.position, _cameraWorldMatrixInv);
    output._viewPosition = output.position.xyz;
    output.position = mul(output.position, _cameraProjectionMatrix);

    output._normal = float4(transformNormal(input._normal, (float3x3)worldMatrix), 0);

    return output;
}

VS_OUTPUT VSMain(StaticMeshVertex input)
{
    return TransformStaticMeshVertex(input, _worldMatrix);
}

VS_OUTPUT VSMainInstanced(StaticMeshVertex input, uint instanceID : SV_InstanceID)
{
    const float4x4 worldMatrix = _staticMeshInstances[_firstInstance + instanceID]._worldMatrix;
    const float viewDistance = distance(worldMatrix._41_42_43, float3(_lodViewPositionX, _lodViewPositionY, _lodViewPositionZ));
    if (viewDistance < _minimumViewDistance || viewDistance >= _maximumViewDistance)
    {
        // 이 상세도가 담당하지 않는 거리의 인스턴스는 클립 공간 밖의 한 점으로 모아 버린다.
        VS_OUTPUT culled = (VS_OUTPUT)0;
        culled.position = float4(0.0f, 0.0f, -1.0f, 1.0f);
        return culled;
    }
    return TransformStaticMeshVertex(input, worldMatrix);
}

float3 sampleWorldNormal(VS_OUTPUT input)
{
    const float3 normal = safeNormal(input._normal.xyz);
    if (_normalTexture == DK_MISSING_MATERIAL_TEXTURE)
        return normal;

    const float3 dx = ddx(input._worldOffset);
    const float3 dy = ddy(input._worldOffset);
    const float2 uvDx = ddx(input._uv);
    const float2 uvDy = ddy(input._uv);
    const float determinant = uvDx.x * uvDy.y - uvDx.y * uvDy.x;
    const float3 dU = (dx * uvDy.y - dy * uvDx.y) * sign(determinant);
    const float3 dV = (dy * uvDx.x - dx * uvDy.x) * sign(determinant);
    const float3 tangent = dU - normal * dot(normal, dU);
    const float lengthSquared = dot(tangent, tangent);
    if (lengthSquared <= 1e-30f)
        return normal;

    const float3 T = tangent * rsqrt(lengthSquared);
    const float3 B = cross(normal, T) * sign(dot(cross(normal, T), dV));
    float3 mapped = getTexture(_normalTexture).SampleGrad(bilinearRepeatSampler, input._uv, uvDx, uvDy).xyz * 2.0f - 1.0f;
    mapped.xy *= _normalScale;
    return safeNormal(T * mapped.x + B * mapped.y + normal * mapped.z);
}

// 잎 카드가 시선을 마주 보는 정도를 0~1로 반환한다. 옆으로 선 카드는 0에 가까워, 알파에 곱하면 납작한 판이 드러나기 전에 사라진다.
float evaluateLeafCardFacing(float3 viewPosition)
{
    const float3 planeNormal = cross(ddx(viewPosition), ddy(viewPosition));
    const float facing = abs(dot(planeNormal, viewPosition)) * rsqrt(max(dot(planeNormal, planeNormal) * dot(viewPosition, viewPosition), 1e-30f));
    return smoothstep(0.04f, 0.32f, facing);
}

// alphaScale을 곱한 알파가 컷오프에 걸리는 픽셀을 버리고, 남는 픽셀의 디퓨즈 텍스처 색을 반환한다.
float4 sampleAlphaTestedDiffuse(float2 uv, float alphaScale)
{
    const float4 albedo = getTexture(_diffuseTexture).Sample(bilinearRepeatSampler, uv);
    const float alpha = albedo.w * _opacity * alphaScale;
    if (alpha <= 0.0f || alpha < _alphaCutoff)
        clip(-1);
    return albedo;
}

// 깊이 전용 섀도 패스에서 알파 테스트만 수행한다.
void PSMainShadow(VS_OUTPUT input)
{
    sampleAlphaTestedDiffuse(input._uv, 1.0f);
}

GBufferOutput PSMain(VS_OUTPUT input)
{
    const float alphaScale = _foliageTransmission > 0.0f ? evaluateLeafCardFacing(input._viewPosition) : 1.0f;
    const float4 albedo = sampleAlphaTestedDiffuse(input._uv, alphaScale);
    const float3 normal = sampleWorldNormal(input);

    float metallic = _metallic;
    float roughness = _roughness;
    if (_metallicRoughnessTexture != DK_MISSING_MATERIAL_TEXTURE)
    {
        const float4 packed = getTexture(_metallicRoughnessTexture).Sample(bilinearRepeatSampler, input._uv);
        roughness *= packed.g;
        metallic *= packed.b;
    }
    float occlusion = 1.0f;
    if (_occlusionTexture != DK_MISSING_MATERIAL_TEXTURE)
        occlusion = lerp(1.0f, getTexture(_occlusionTexture).Sample(bilinearRepeatSampler, input._uv).r, _occlusionStrength);

    GPUASSERT(_foliageTransmission >= 0.0f && _foliageTransmission <= 1.0f);
    return writeGBuffer(albedo.rgb, normal, metallic, roughness, 0, occlusion, _foliageTransmission);
}

#endif
