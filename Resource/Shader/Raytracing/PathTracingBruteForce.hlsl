#ifndef __DEFINE_PATHTRACING_BRUTEFORCE__
#define __DEFINE_PATHTRACING_BRUTEFORCE__

#include "CommonTexture.hlsl"
#include "CommonRendering.hlsl"

#define BINDLESSVERTEXARRAY_SPACE DK_REGISTER_SPACE(DK_BINDLESS_VERTEX_SPACE)
#define BINDLESSINDEXARRAY_SPACE DK_REGISTER_SPACE(DK_BINDLESS_INDEX_SPACE)
#define BINDLESSMATERIALARRAY_SPACE DK_REGISTER_SPACE(DK_BINDLESS_MATERIAL_SPACE)

cbuffer RaytracingConstants : register(b1)
{
    TextureParameter _accumulateTextureUAV;
    TextureParameter _targetUAV;
    uint _sampleCount;
    uint _samplingMode;
};

RaytracingAccelerationStructure gTLAS : register(t0);

#define DK_SHADER_STATIC_VERTEX
#include "ShaderStructures.h"
#undef DK_SHADER_STATIC_VERTEX

StructuredBuffer<StaticMeshVertex> gVertices[] : register(t0, BINDLESSVERTEXARRAY_SPACE);
StructuredBuffer<uint> gIndices[]  : register(t0, BINDLESSINDEXARRAY_SPACE);
struct Material
{
    TextureParameter _diffuseTexture;
    float _opacity;
};
StructuredBuffer<Material> gMaterials[] : register(t0, BINDLESSMATERIALARRAY_SPACE);

struct RayPayload
{
    uint depth;
    uint rngState;
    float4 color;
};

float RandomValue(inout uint state)
{
    state *= (state + 195439) * (state + 124395) * (state + 845921);
    return state / 4294967295.0;
}

float3 RandomHemisphereDirection(uniform bool useCos, float3 normal, inout uint state)
{
    float3 N = normalize(normal);

    // N을 로컬 Z축으로 하는 직교 기저.
    float s = 2.0 * step(0.0, N.z) - 1.0;       // s는 항상 -1 또는 +1이므로 N.z == 0에서도 안전합니다.
    float a = -1.0 / (s + N.z);                 // s의 특성 때문에 a는 항상 양수
    float b = N.x * N.y * a;
    float3 T = float3(1.0 + s * N.x * N.x * a, s * b, -s * N.x);
    float3 B = float3(b, s + N.y * N.y * a, -N.y);

    // +Z가 법선인 반구 기준 샘플링
    float u1 = RandomValue(state);
    float u2 = RandomValue(state);
    float sinPhi, cosPhi;
    sincos(PI2 * u2, sinPhi, cosPhi);

    float z = useCos ? sqrt(1.0 - u1) : u1;
    float r = sqrt(max(0.0, 1.0 - z * z));
    float x = (r * cosPhi);
    float y = (r * sinPhi);

    // 로컬 +Z를 표면 법선 N으로 변환합니다.
    return x * T + y * B + z * N;
}

// ============================================================
// Ray Generation
// ============================================================
[shader("raygeneration")]
void RayGen()
{
    uint2 pixel = DispatchRaysIndex().xy;
    const uint2 size = DispatchRaysDimensions().xy;

#if 1
    uint rngState = (pixel.y * size.x + pixel.x) + _rngState + _sampleCount * 747796405u;
    const float2 jitter = float2(RandomValue(rngState), RandomValue(rngState));
    pixel = pixel + jitter;
    //일반적인 [0, 1) jitter는 정수 변환에서 사라집니다. 출력 좌표는 그대로 두고, 광선 생성용 좌표만 실수로 계산해야 합니다.
    const float2 uv = (float2(pixel) + jitter) / float2(size);
#else
    const float2 uv = (float2(pixel) + 0.5) / float2(size);
#endif

    float2 ndc = uv * 2.0 - 1.0;
    ndc.y = -ndc.y;
    const float nearPlaneHalfHeightWS = _nearDistance * getFOVTangent();
    const float nearPlaneHalfWidthWS = nearPlaneHalfHeightWS * ((float)_resolution.x / (float)_resolution.y);
    const float3 rayDirToNearPlaneWS = 
                                getViewForwardDirection() * _nearDistance 
                                + getViewRightDirection() * nearPlaneHalfWidthWS * ndc.x 
                                + getViewUpDirection() * nearPlaneHalfHeightWS * ndc.y;

    RayDesc ray;
    ray.Origin = getViewPosition();
    ray.Direction = normalize(rayDirToNearPlaneWS);
    ray.TMin = 0.001;
    ray.TMax = 10000.0;

    const uint rayCount = 1;
    float4 tempColor = float4(0, 0, 0, 0);
    RayPayload payload;
    payload.rngState = rngState;
    for (uint i = 0; i < rayCount; ++i)
    {
        payload.depth = 1;
        payload.color = float4(0, 0, 0, 1);
        TraceRay(gTLAS, RAY_FLAG_CULL_BACK_FACING_TRIANGLES, 0xFF, 0, 1, 0, ray, payload);

        tempColor += payload.color;
    }

    tempColor /= rayCount;

    RWTexture2D<float4> accumulation = getTextureRW(_accumulateTextureUAV);
    RWTexture2D<float4> output = getTextureRW(_targetUAV);

    float3 average;
    [branch]
    if (_sampleCount == 0)
    {
        // 최초 실행 또는 리셋: 초기화되지 않은 이전 텍스처 값을 읽지 않습니다.
        average = tempColor.rgb;
    }
    else
    {
        const float3 previousAverage = accumulation[pixel].rgb;
        const float weight = 1.0 / (float(_sampleCount) + 1.0);
        average = previousAverage + (tempColor.rgb - previousAverage) * weight;
    }

    accumulation[pixel] = float4(average, 1.0);
    output[pixel] = float4(pow(max(average, 0.0), 1.0 / 2.2), 1.0);
}

// ============================================================
// Miss
// ============================================================
[shader("miss")]
void Miss(inout RayPayload payload)
{
#if PATHTRACING_MODE == 1
    payload.color = float4(1, 1, 1, 1.0);
#else
    const float height = normalize(WorldRayDirection()).y;
    const float3 horizonColor = float3(1.0, 0.38, 0.16);
    const float3 sunsetColor = float3(0.55, 0.24, 0.36);
    const float3 zenithColor = float3(0.08, 0.12, 0.28);
    const float3 groundColor = float3(0.08, 0.05, 0.06);

    float3 skyColor = lerp(horizonColor, sunsetColor, smoothstep(0.0, 0.3, height));
    skyColor = lerp(skyColor, zenithColor, smoothstep(0.2, 0.85, height));
    skyColor = lerp(skyColor, groundColor, smoothstep(0.0, 0.25, -height));
    payload.color = float4(skyColor, 1.0);
#endif
}

// ============================================================
// Closest Hit
// ============================================================
[shader("closesthit")]
void ClosestHit(inout RayPayload payload, in BuiltInTriangleIntersectionAttributes attributes)
{
    if(payload.depth >= 3)
	{
		payload.color = float4(0, 0, 0, 1);
		return;
	}

    uint subMeshIndex = InstanceID();
    uint primitiveIndex = PrimitiveIndex();

    uint index0 = gIndices[NonUniformResourceIndex(subMeshIndex)][primitiveIndex * 3 + 0];
    uint index1 = gIndices[NonUniformResourceIndex(subMeshIndex)][primitiveIndex * 3 + 1];
    uint index2 = gIndices[NonUniformResourceIndex(subMeshIndex)][primitiveIndex * 3 + 2];

    const float3 p0 = gVertices[NonUniformResourceIndex(subMeshIndex)][index0]._position;
    const float3 p1 = gVertices[NonUniformResourceIndex(subMeshIndex)][index1]._position;
    const float3 p2 = gVertices[NonUniformResourceIndex(subMeshIndex)][index2]._position;

    const float3 n0 = gVertices[NonUniformResourceIndex(subMeshIndex)][index0]._normal;
    const float3 n1 = gVertices[NonUniformResourceIndex(subMeshIndex)][index1]._normal;
    const float3 n2 = gVertices[NonUniformResourceIndex(subMeshIndex)][index2]._normal;

    const float2 uv0 = gVertices[NonUniformResourceIndex(subMeshIndex)][index0]._uv;
    const float2 uv1 = gVertices[NonUniformResourceIndex(subMeshIndex)][index1]._uv;
    const float2 uv2 = gVertices[NonUniformResourceIndex(subMeshIndex)][index2]._uv;

    float b1 = attributes.barycentrics.x;
    float b2 = attributes.barycentrics.y;
    float b0 = 1.0 - b1 - b2;

    float3 hitPosition = p0 * b0 + p1 * b1 + p2 * b2; 
    float3 hitNormal = n0 * b0 + n1 * b1 + n2 * b2; 
    float2 uv = uv0 * b0 + uv1 * b1 + uv2 * b2;

    float3x4 objectToWorld = ObjectToWorld3x4();
    float3 hitPositionWS = mul(objectToWorld, float4(hitPosition, 1.0));
    float3 hitNormalWS = normalize(hitNormal);//mul((float3x3)objectToWorld, hitNormal);

    Material material = gMaterials[NonUniformResourceIndex(subMeshIndex)][0];
    Texture2D<float4> diffuseTexture = getTexture(NonUniformResourceIndex(material._diffuseTexture));
    const float4 diffuse = diffuseTexture.SampleLevel(bilinearRepeatSampler, uv, 0.0);

    const uint sampleCount = 1;
	float3 Lo = float3(0, 0, 0);
	for(uint i = 0; i < sampleCount; ++i)
	{
        float pdf;
        float3 wi;
        [branch]
        if(_samplingMode == 1)
        {
            wi = RandomHemisphereDirection(true, hitNormalWS, payload.rngState);
            float cosTheta = max(dot(hitNormalWS, wi), 0.0);
            pdf = cosTheta / PI;
        }
        else
        {
            wi = RandomHemisphereDirection(false, hitNormalWS, payload.rngState);
            pdf = 1.0 / PI2;
        }
		// if(roughness < 0.2)
		// {
		// 	    wi = normalize(-V + 2 * dot(V, hitNormalWS) * hitNormalWS);
		// }

		//hitValue._prevMonteCarlo = wi;

        RayDesc ray;
        ray.Origin = hitPositionWS;
        ray.Direction = wi;
        ray.TMin = 0.001;
        ray.TMax = 10000.0;

        RayPayload payload2;
        payload2.depth = payload.depth + 1;
        payload2.rngState = payload.rngState;
        payload2.color = float4(0, 0, 0, 1);
        TraceRay(gTLAS, RAY_FLAG_CULL_BACK_FACING_TRIANGLES, 0xFF, 0, 1, 0, ray, payload2);

		const float3 brdf = diffuse.xyz / PI; //EvaluateBRDF(hitNormalWS, V, wi, hitColor, roughness, metallic);
		const float3 Li = payload2.color.xyz;
		const float cosTheta = dot(hitNormalWS, wi);
        [branch]
		if (_samplingMode == 1)
            Lo += diffuse.rgb * Li; // pdf가 0이 나올수 있어서 나눗셈을 하면안됨. 마침 cossampling시에는 pdf가 약분됨
        else
            Lo += (brdf * Li * max(dot(hitNormalWS, wi), 0.0)) / pdf;

        payload.rngState = payload2.rngState;
	}

    // if (diffuse.a <= 0.0)
    // {
    //     IgnoreHit();
    //     return;
    // }

    payload.color = float4((Lo / sampleCount), 1);
    //payload.color = float4(0, 1, 1, 1);
}

#endif
