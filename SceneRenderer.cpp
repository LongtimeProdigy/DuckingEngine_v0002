#include "stdafx.h"
#include "SceneRenderer.h"

#include "DuckingEngine.h"
#include "RenderModule.h"
#include "RaytracingRenderer.h"
#include "SceneObjectManager.h"
#include "Camera.h"
#include "StaticMeshComponent.h"
#include "SkinnedMeshComponent.h"
#include "Model.h"
#include "SceneObject.h"
#include "Material.h"
#if defined(_DK_DEBUG_)
#include "EditorDebugDrawManager.h"
#endif
#include "SceneManager.h"
#include "ResourceManager.h"
#include "ShaderCompiler.h"
#include "Resource/Material/GrassTiles.h"
#include "Resource/Material/Atmosphere/AtmosphereLimits.h"

#include <DirectXCollision.h>
#include <random>

namespace DK
{
#if defined(_DK_DEBUG_)
    void AtmosphereAbsorptionLayer::validate([[maybe_unused]] uint32 layerIndex) const
    {
        for (uint32 channel = 0; channel < DK_COUNT_OF(_extinction); ++channel)
            DK_ASSERT_LOG(std::isfinite(_extinction[channel]) && _extinction[channel] >= 0.0f, "Absorption layer %u: invalid _extinction[%u]=%g", layerIndex, channel, _extinction[channel]);
        DK_ASSERT_LOG(std::isfinite(_strength) && _strength >= 0.0f, "Absorption layer %u: invalid _strength=%g", layerIndex, _strength);
        DK_ASSERT_LOG(std::isfinite(_peakRadius) && _peakRadius >= 0.0f, "Absorption layer %u: invalid _peakRadius=%g", layerIndex, _peakRadius);
        DK_ASSERT_LOG(std::isfinite(_lowerWidth) && _lowerWidth > 0.0f, "Absorption layer %u: invalid _lowerWidth=%g", layerIndex, _lowerWidth);
        DK_ASSERT_LOG(std::isfinite(_upperWidth) && _upperWidth > 0.0f, "Absorption layer %u: invalid _upperWidth=%g", layerIndex, _upperWidth);
        if (_strength > 0.0f && (_extinction[0] > 0.0f || _extinction[1] > 0.0f || _extinction[2] > 0.0f))
            DK_ASSERT_LOG(_peakRadius >= _lowerWidth, "Absorption layer %u: inner radius is negative, _peakRadius=%g, _lowerWidth=%g", layerIndex, _peakRadius, _lowerWidth);
    }

    void CloudConstantBuffer::validate() const
    {
        DK_ASSERT_LOG(std::isfinite(_cloudBaseHeight) && _cloudBaseHeight >= 0.0f && std::isfinite(_cloudTopHeight) && _cloudTopHeight > _cloudBaseHeight, "Invalid cloud base or top height");
        DK_ASSERT_LOG(_cloudCoverage >= 0.0f && _cloudCoverage <= 1.0f, "Cloud coverage must be in [0, 1]");
        DK_ASSERT_LOG(std::isfinite(_cloudExtinction) && _cloudExtinction > 0.0f, "Cloud extinction must be positive");
        DK_ASSERT_LOG(std::isfinite(_cloudWeatherPeriod) && _cloudWeatherPeriod > 0.0f && std::isfinite(_cloudShapePeriod) && _cloudShapePeriod > 0.0f && std::isfinite(_cloudDetailPeriod) && _cloudDetailPeriod > 0.0f, "Invalid cloud noise scale");
        DK_ASSERT_LOG(std::isfinite(_cloudWindSpeedXZ[0]) && std::isfinite(_cloudWindSpeedXZ[1]), "Invalid cloud wind speed");
        DK_ASSERT_LOG(_cloudScatteringAlbedo >= 0.0f && _cloudScatteringAlbedo <= 1.0f, "Cloud scattering albedo must be in [0, 1]");
        DK_ASSERT_LOG(_cloudHistoryWeight >= 0.0f && _cloudHistoryWeight < 1.0f, "Cloud history weight must be in [0, 1)");
    }

    void AtmosphereConstantBuffer::validate() const
    {
        DK_ASSERT_LOG(std::isfinite(_densityReferenceRadius) && _densityReferenceRadius > 0.0f, "Invalid _densityReferenceRadius=%g", _densityReferenceRadius);
        DK_ASSERT_LOG(std::isfinite(_densityTransitionRadius) && _densityTransitionRadius > 0.0f && _densityTransitionRadius < _densityReferenceRadius, "Invalid _densityTransitionRadius=%g, _densityReferenceRadius=%g", _densityTransitionRadius, _densityReferenceRadius);
        DK_ASSERT_LOG(std::isfinite(_atmosphereRadius) && _atmosphereRadius > _densityTransitionRadius, "Invalid _atmosphereRadius=%g, _densityTransitionRadius=%g", _atmosphereRadius, _densityTransitionRadius);
        DK_ASSERT_LOG(std::isfinite(_rayleighHeight) && _rayleighHeight > 0.0f, "Invalid _rayleighHeight=%g", _rayleighHeight);
        DK_ASSERT_LOG(std::isfinite(_mieHeight) && _mieHeight > 0.0f, "Invalid _mieHeight=%g", _mieHeight);
        DK_ASSERT_LOG(std::isfinite(_scatteringScale) && _scatteringScale >= 0.0f, "Invalid _scatteringScale=%g", _scatteringScale);
        DK_ASSERT_LOG(std::isfinite(_rayleighScale) && _rayleighScale >= 0.0f, "Invalid _rayleighScale=%g", _rayleighScale);
        DK_ASSERT_LOG(std::isfinite(_mieScale) && _mieScale >= 0.0f, "Invalid _mieScale=%g", _mieScale);
        DK_ASSERT_LOG(std::isfinite(_mieAbsorptionScale) && _mieAbsorptionScale >= 0.0f, "Invalid _mieAbsorptionScale=%g", _mieAbsorptionScale);
        DK_ASSERT_LOG(std::isfinite(_mieAnisotropy), "Invalid _mieAnisotropy=%g", _mieAnisotropy);
        DK_ASSERT_LOG(std::isfinite(_sunDegree), "Invalid _sunDegree=%g", _sunDegree);
        DK_ASSERT_LOG(std::isfinite(_sunIrradiance) && _sunIrradiance >= 0.0f, "Invalid _sunIrradiance=%g", _sunIrradiance);
        for (uint32 channel = 0; channel < DK_COUNT_OF(_sunColor); ++channel)
        {
            DK_ASSERT_LOG(std::isfinite(_sunColor[channel]) && _sunColor[channel] >= 0.0f, "Invalid _sunColor[%u]=%g", channel, _sunColor[channel]);
            DK_ASSERT_LOG(std::isfinite(_planetCentre[channel]), "Invalid _planetCentre[%u]=%g", channel, _planetCentre[channel]);
        }
        DK_ASSERT_LOG(std::isfinite(_fogExtinction) && _fogExtinction >= 0.0f, "Invalid _fogExtinction=%g", _fogExtinction);
        DK_ASSERT_LOG(std::isfinite(_fogBaseWorldHeight), "Invalid _fogBaseWorldHeight=%g", _fogBaseWorldHeight);
        DK_ASSERT_LOG(std::isfinite(_fogFalloffHeight) && _fogFalloffHeight > 0.0f, "Invalid _fogFalloffHeight=%g", _fogFalloffHeight);
        DK_ASSERT_LOG(_fogAnisotropy >= 0.0f && _fogAnisotropy < 1.0f, "Invalid _fogAnisotropy=%g", _fogAnisotropy);
        DK_ASSERT_LOG(_surfaceBounceSamples <= SURFACE_BOUNCE_MAX_SAMPLES, "Invalid _surfaceBounceSamples=%u, maximum=%u", _surfaceBounceSamples, SURFACE_BOUNCE_MAX_SAMPLES);
        for (uint32 index = 0; index < DK_COUNT_OF(_absorptionLayers); ++index)
            _absorptionLayers[index].validate(index);
    }
#endif

	static bool intersectsGeometryFrustum(const StaticMeshInstanceChunk& chunk, const DKArray<float4, 6>& frustumPlanes)
	{
		for (const float4& plane : frustumPlanes)
		{
			const float x = plane.x >= 0.0f ? chunk._maximum.x : chunk._minimum.x;
			const float y = plane.y >= 0.0f ? chunk._maximum.y : chunk._minimum.y;
			const float z = plane.z >= 0.0f ? chunk._maximum.z : chunk._minimum.z;
			if (plane.x * x + plane.y * y + plane.z * z + plane.w < 0.0f)
				return false;
		}
		return true;
	}

	// 묶음 안에 주 카메라에서 [minimumViewDistance, maximumViewDistance) 거리에 있는 인스턴스가 있을 수 있는지 반환한다.
	static bool intersectsViewDistanceRange(const StaticMeshInstanceChunk& chunk, const float3& viewPosition, const float minimumViewDistance, const float maximumViewDistance)
	{
		const float3 nearest(Math::clamp(viewPosition.x, chunk._minimum.x, chunk._maximum.x), Math::clamp(viewPosition.y, chunk._minimum.y, chunk._maximum.y), Math::clamp(viewPosition.z, chunk._minimum.z, chunk._maximum.z));
		const float3 farthest(viewPosition.x < 0.5f * (chunk._minimum.x + chunk._maximum.x) ? chunk._maximum.x : chunk._minimum.x, viewPosition.y < 0.5f * (chunk._minimum.y + chunk._maximum.y) ? chunk._maximum.y : chunk._minimum.y, viewPosition.z < 0.5f * (chunk._minimum.z + chunk._maximum.z) ? chunk._maximum.z : chunk._minimum.z);
		const float3 toNearest = nearest - viewPosition;
		const float3 toFarthest = farthest - viewPosition;
		return toNearest.length() < maximumViewDistance && toFarthest.length() >= minimumViewDistance;
	}

	// 묶음 아래의 지형 높이가 GPU에 올라와 있는지 반환한다. 지형이 없는 곳은 높이를 따를 필요가 없으므로 true다.
	static bool isTerrainResident(const StaticMeshInstanceChunk& chunk, const TerrainStreamingConstants& streaming)
	{
		const int32 sampleX = static_cast<int32>(floorf((0.5f * (chunk._minimum.x + chunk._maximum.x) - streaming._terrainOriginWorldX) / streaming._terrainSampleWorldSpacing)) - streaming._terrainMinimumSampleX;
		const int32 sampleZ = static_cast<int32>(floorf((0.5f * (chunk._minimum.z + chunk._maximum.z) - streaming._terrainOriginWorldZ) / streaming._terrainSampleWorldSpacing)) - streaming._terrainMinimumSampleZ;
		if (sampleX < 0 || sampleZ < 0 || sampleX >= static_cast<int32>(streaming._terrainCellCountX) || sampleZ >= static_cast<int32>(streaming._terrainCellCountZ))
			return true;

		const uint32 sectionIndexX = static_cast<uint32>(sampleX) / streaming._terrainSectionCellCountPerSide;
		const uint32 sectionIndexZ = static_cast<uint32>(sampleZ) / streaming._terrainSectionCellCountPerSide;
		const TerrainSectionConstants& section = streaming._terrainSections[sectionIndexZ % TERRAIN_SECTION_SLOT_COUNT_PER_SIDE * TERRAIN_SECTION_SLOT_COUNT_PER_SIDE + sectionIndexX % TERRAIN_SECTION_SLOT_COUNT_PER_SIDE];
		return section._terrainSectionResident != 0 && section._terrainSectionIndexX == sectionIndexX && section._terrainSectionIndexZ == sectionIndexZ;
	}

	// 지구 오존층 흡수 프리셋이다. 물리 상수이므로 하드코딩하며, Hillaire 2020과 같은 RGB 흡수 계수와 고도 25 km 피크·위아래 15 km 폭의 텐트 프로파일을 사용한다.
	static AtmosphereAbsorptionLayer makeEarthOzoneLayer(const float densityReferenceRadius)
	{
		AtmosphereAbsorptionLayer layer;
		layer._extinction[0] = 0.650e-6f;
		layer._extinction[1] = 1.881e-6f;
		layer._extinction[2] = 0.085e-6f;
		layer._strength = 1.0f;
		layer._peakRadius = densityReferenceRadius + 25000.0f;
		layer._lowerWidth = 15000.0f;
		layer._upperWidth = 15000.0f;
		return layer;
	}

	static std::random_device rd;
	static std::mt19937 gen(rd());
	//static std::normal_distribution<float> dist(0, 1);

	bool SceneRenderer::initialize(HardwareSpec hardwareSpec)
	{
		_atmosphereQuality = hardwareSpec == HardwareSpec::Low ? AtmosphereQuality::Low : AtmosphereQuality::Production;
		_atmosphereConstantBufferData._absorptionLayers[0] = makeEarthOzoneLayer(_atmosphereConstantBufferData._densityReferenceRadius);

#if defined(_DK_DEBUG_)
        _atmosphereConstantBufferData.validate();
        validateShadowCascadeParameters();
        _cloudConstantBufferData.validate();
#endif
		if (initialize_createRenderPass() == false)
			return false;
		if (initialize_renderPassHandles() == false || initialize_createMaterialDefinition() == false)
			return false;
		return initialize_createSceneConstantBuffer();
	}

	bool SceneRenderer::initialize_renderPassHandles()
	{
		RenderModule& renderModule = DuckingEngine::getInstance().GetRenderModuleWritable();

		_cloudNoisePass = renderModule.findRenderPass("CloudNoisePass");
		_cloudShadowPass = renderModule.findRenderPass("AtmosphereCloudShadowPass");
		_cloudSkyPass = renderModule.findRenderPass("AtmosphereCloudSkyPass");
		_transmittancePass = renderModule.findRenderPass("AtmosphereTransmittancePass");
		_multipleScatteringPass = renderModule.findRenderPass("AtmosphereMultipleScatteringPass");
		_surfaceBouncePass = renderModule.findRenderPass("AtmosphereSurfaceBouncePass");
		_skyLightingPass = renderModule.findRenderPass("AtmosphereSkyLightingPass");
		_oceanPass = renderModule.findRenderPass("OceanRenderPass");
		_gbufferResolvePass = renderModule.findRenderPass("GBufferRenderPass");
		_ambientOcclusionPass = renderModule.findRenderPass("AmbientOcclusionRenderPass");
		_atmospherePass = renderModule.findRenderPass("AtmosphereRenderPass");
		_bloomHorizontalPass = renderModule.findRenderPass("BloomHorizontalRenderPass");
		_bloomVerticalPass = renderModule.findRenderPass("BloomVerticalRenderPass");
		_finalOutputPass = renderModule.findRenderPass("FinalOutputRenderPass");

		_mainGeometryPass = renderModule.findRenderPass("MainRenderPass");
		_mainGeometryClearPass = renderModule.findRenderPassInstance("MainGeometryClearPass");

		const char* const shadowCascadePassNames[] = { "ShadowCascadePass0", "ShadowCascadePass1", "ShadowCascadePass2", "ShadowCascadePass3" };
		static_assert(DK_COUNT_OF(shadowCascadePassNames) == DK_SHADOW_CASCADE_COUNT);
		for (uint32 cascadeIndex = 0; cascadeIndex < DK_SHADOW_CASCADE_COUNT; ++cascadeIndex)
		{
			_shadowCascadePasses[cascadeIndex] = renderModule.findRenderPassInstance(shadowCascadePassNames[cascadeIndex]);
			if (_shadowCascadePasses[cascadeIndex] == nullptr)
				return false;
		}

		if (_cloudNoisePass == nullptr || _cloudShadowPass == nullptr || _cloudSkyPass == nullptr || _transmittancePass == nullptr || _multipleScatteringPass == nullptr ||
			_surfaceBouncePass == nullptr || _skyLightingPass == nullptr || _oceanPass == nullptr ||
			_ambientOcclusionPass == nullptr || _gbufferResolvePass == nullptr || _atmospherePass == nullptr || _bloomHorizontalPass == nullptr ||
			_bloomVerticalPass == nullptr || _finalOutputPass == nullptr || _mainGeometryPass == nullptr ||
			_mainGeometryClearPass == nullptr)
			return false;

		using Size = RenderTargetDefinition::Size;
		bool (*const hasGeometryOutputs)(const RenderTarget*) = [](const RenderTarget* target)
		{
			if (target == nullptr)
				return false;

			const RenderTargetDefinition& definition = target->_definition;
			DK_ASSERT_LOG(definition._colorCount != 3 || (definition._colors[0]._nameHash == StringUtil::hash("Albedo") && definition._colors[1]._nameHash == StringUtil::hash("Normal") && definition._colors[2]._nameHash == StringUtil::hash("Material")), "Invalid geometry output semantics");
			return definition._colorCount == 3 && definition._depth._srv &&
				definition._colors[0]._srv && definition._colors[1]._srv && definition._colors[2]._srv;
		};
		const RenderTarget* gbuffer = _mainGeometryPass->_binding._target;
		if (hasGeometryOutputs(gbuffer) == false || gbuffer->_definition._size != Size::Window || _oceanPass->_binding._target != gbuffer
			|| gbuffer->_definition._depth._format != DXGI_FORMAT_D32_FLOAT_S8X24_UINT
			|| _mainGeometryClearPass->_binding._target != gbuffer)
			return false;

		static_assert(DK_SHADOW_CASCADE_MAP_SIZE > 0u && DK_SHADOW_CASCADE_MAP_SIZE % (2u * SURFACE_BOUNCE_GRID) == 0u);
		for (uint32 cascadeIndex = 0; cascadeIndex < DK_SHADOW_CASCADE_COUNT; ++cascadeIndex)
		{
			// 마지막 캐스케이드만 지면 반사광 계산에 쓸 표면 정보를 담고, 나머지는 깊이만 담는다.
			const RenderPassInstance* pass = _shadowCascadePasses[cascadeIndex];
			const RenderTarget* target = pass->_binding._target;
			const bool validOutputs = cascadeIndex == DK_LAST_SHADOW_CASCADE_INDEX
				? hasGeometryOutputs(target) && target->_definition._depth._format == DXGI_FORMAT_D32_FLOAT_S8X24_UINT
				: target != nullptr && target->_definition._colorCount == 0 && target->_definition._depth._srv && target->_definition._depth._format == DXGI_FORMAT_D32_FLOAT;
			if (validOutputs == false || target->_definition._size != Size::Fixed || pass->_binding._store != RenderPassStoreAction::ShaderRead)
				return false;

			const RenderPassTargets& map = pass->_binding._target->_targets;
			const bool matchingSize = map._width == DK_SHADOW_CASCADE_MAP_SIZE && map._height == DK_SHADOW_CASCADE_MAP_SIZE;
			DK_ASSERT_LOG(matchingSize, "Shadow cascade target is %ux%u, expected %ux%u", map._width, map._height, DK_SHADOW_CASCADE_MAP_SIZE, DK_SHADOW_CASCADE_MAP_SIZE);
			if (matchingSize == false)
				return false;
		}

		const RenderPass* postProcess[] = { _ambientOcclusionPass, _gbufferResolvePass, _atmospherePass, _bloomHorizontalPass, _bloomVerticalPass };
		for (const RenderPass* pass : postProcess)
		{
			const RenderTarget* target = pass->_binding._target;
			if (target == nullptr || target->_definition._size != Size::Window || target->_definition._colorCount != 1 || target->_definition._colors[0]._srv == false || target == gbuffer)
				return false;
		}
		const RenderTarget* lighting = _gbufferResolvePass->_binding._target;
		const RenderTarget* atmosphere = _atmospherePass->_binding._target;
		const RenderTarget* horizontal = _bloomHorizontalPass->_binding._target;
		const RenderTarget* vertical = _bloomVerticalPass->_binding._target;
		if (lighting == atmosphere || horizontal == atmosphere || vertical == atmosphere || vertical == horizontal)
			return false;

		const RenderTarget* finalTarget = _finalOutputPass->_binding._target;
		if (finalTarget == nullptr || finalTarget->_definition._size != Size::SwapChain)
			return false;

		return true;
	}

	const bool parseRootConstant32BitParameter(TiXmlElement* pipelineChildNode, const ScopeString<DK_MAX_PATH>& renderPassGroupPath, Pipeline::CreateInfo& pipelineCreateInfo)
	{
		const char* bufferName = pipelineChildNode->Attribute("Buffer");
		if (bufferName == nullptr || bufferName[0] == '\0')
		{
			DK_ASSERT_LOG(false, "RootConstant항목에는 반드시 Buffer Attribute가 존재해야합니다.\nFile: %s", renderPassGroupPath.c_str());
			return false;
		}

		RootConstant32BitParameter parameter;
		parameter._bufferNameHash = StringUtil::registerHash(bufferName);
#if defined(_DK_DEBUG_)
		parameter._bufferName = bufferName;
#endif
		pipelineCreateInfo._rootConstant32BitParameter.push_back(DK::move(parameter));

		return true;
	}

	bool appendPipelinePermutations(const TiXmlElement& node, const DKString& name, const Pipeline::CreateInfo& base, RenderPass::CreateInfo& renderPass)
	{
		DKVector<DKVector<DKString>> combinations;
		if (parsePipelinePermutations(node, combinations) == false)
			return false;

		for (uint32 index = 0; index < combinations.size(); ++index)
		{
			Pipeline::CreateInfo variant = base;
			variant._defines = DK::move(combinations[index]);
			const DKString variantName = pipelinePermutationName(name, index);
#if defined(_DK_DEBUG_)
			variant._pipelineName = variantName;
#endif
			renderPass._pipelineArr.push_back(DKPair<DKString, Pipeline::CreateInfo>(variantName, DK::move(variant)));
		}
		return true;
	}

	static bool parseTargetExtent(const char* text, uint32& extent)
	{
		if (text == nullptr || *text == '\0')
			return false;

		uint32 value = 0;
		for (; *text != '\0'; ++text)
		{
			if (*text < '0' || *text > '9')
				return false;
			value = value * 10 + (*text - '0');
			if (value > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION)
				return false;
		}
		extent = value;
		return extent != 0;
	}

	static bool parseTargetAttachment(const TiXmlElement& node, bool depth, RenderTargetDefinition::Attachment& attachment)
	{
		const char* format = node.Attribute("Format");
		if (format == nullptr)
			return false;

		struct FormatEntry
		{
			const char* _name;
			DXGI_FORMAT _format;
			bool _depth;
		};
		const FormatEntry formats[] = {
			{ "R8G8B8A8_UNORM", DXGI_FORMAT_R8G8B8A8_UNORM, false },
			{ "R16G16B16A16_FLOAT", DXGI_FORMAT_R16G16B16A16_FLOAT, false },
			{ "R32G32B32A32_FLOAT", DXGI_FORMAT_R32G32B32A32_FLOAT, false },
			{ "R11G11B10_FLOAT", DXGI_FORMAT_R11G11B10_FLOAT, false },
			{ "D16_UNORM", DXGI_FORMAT_D16_UNORM, true },
			{ "D24_UNORM_S8_UINT", DXGI_FORMAT_D24_UNORM_S8_UINT, true },
			{ "D32_FLOAT", DXGI_FORMAT_D32_FLOAT, true },
			{ "D32_FLOAT_S8X24_UINT", DXGI_FORMAT_D32_FLOAT_S8X24_UINT, true },
		};
		for (const FormatEntry& entry : formats)
		{
			if (entry._depth == depth && StringUtil::strcmp(entry._name, format) == 0)
			{
				attachment._format = entry._format;
				break;
			}
		}

		if (attachment._format == DXGI_FORMAT_UNKNOWN)
			return false;

		const char* srv = node.Attribute("SRV");
		if (srv != nullptr)
		{
			if (StringUtil::strcmp(srv, "True") == 0)
				attachment._srv = true;
			else if (StringUtil::strcmp(srv, "False") != 0)
				return false;
		}

		return true;
	}

	static bool parseRenderTarget(const TiXmlElement& node, RenderTargetDefinition& definition)
	{
		using Size = RenderTargetDefinition::Size;
		const char* source = node.Attribute("Source");
		const char* size = node.Attribute("Size");
		const char* width = node.Attribute("Width");
		const char* height = node.Attribute("Height");
		if (source != nullptr)
		{
			definition._size = Size::SwapChain;
			return StringUtil::strcmp(source, "SwapChain") == 0 && size == nullptr &&
				width == nullptr && height == nullptr && node.FirstChildElement() == nullptr;
		}
		if (size != nullptr)
		{
			if (StringUtil::strcmp(size, "Window") != 0 || width != nullptr || height != nullptr)
				return false;
		}
		else
		{
			definition._size = Size::Fixed;
			if (parseTargetExtent(width, definition._width) == false || parseTargetExtent(height, definition._height) == false)
				return false;
		}

		for (const TiXmlElement* child = node.FirstChildElement(); child != nullptr; child = child->NextSiblingElement())
		{
			if (StringUtil::strcmp(child->Value(), "Color") == 0)
			{
				const char* name = child->Attribute("Name");
				if (name == nullptr || *name == '\0' || definition._colorCount >= DK_COUNT_OF(definition._colors))
					return false;

#if defined(_DK_DEBUG_)
				for (uint32 i = 0; i < definition._colorCount; ++i)
				{
					DK_ASSERT_LOG(definition._colors[i]._nameHash != StringUtil::hash(name), "Duplicate render target attachment name: %s", name);
				}
#endif

				RenderTargetDefinition::Attachment& color = definition._colors[definition._colorCount++];
#if defined(_DK_DEBUG_)
				color._nameHash = StringUtil::registerHash(name);
				color._name = name;
#endif
				if (parseTargetAttachment(*child, false, color) == false)
					return false;
			}
			else if (StringUtil::strcmp(child->Value(), "Depth") == 0)
			{
				if (definition._depth._format != DXGI_FORMAT_UNKNOWN || parseTargetAttachment(*child, true, definition._depth) == false)
					return false;
			}
			else
				return false;
		}

		return definition._colorCount != 0 || definition._depth._format != DXGI_FORMAT_UNKNOWN;
	}

	static bool parseRenderPassBinding(const TiXmlElement& node, const RenderModule& renderModule, RenderPassBinding& binding)
	{
		const char* target = node.Attribute("Target");
		const char* load = node.Attribute("Load");
		const char* store = node.Attribute("Store");
		if (target == nullptr)
			return load == nullptr && store == nullptr;

		binding._target = renderModule.findRenderTarget(target);
		if (binding._target == nullptr)
			return false;

		if (load != nullptr)
		{
			if (StringUtil::strcmp(load, "Clear") == 0)
				binding._load = RenderPassLoadAction::Clear;
			else if (StringUtil::strcmp(load, "Load") != 0)
				return false;
		}

		if (store != nullptr && StringUtil::strcmp(store, "Keep") != 0)
		{
			if (StringUtil::strcmp(store, "ShaderRead") != 0)
				return false;

			const RenderTargetDefinition& definition = binding._target->_definition;
			for (uint32 i = 0; i < definition._colorCount; ++i)
			{
				if (definition._colors[i]._srv == false)
					return false;
			}

			if (definition._depth._format != DXGI_FORMAT_UNKNOWN && definition._depth._srv == false)
				return false;

			binding._store = RenderPassStoreAction::ShaderRead;
		}

		return true;
	}

	bool SceneRenderer::initialize_createRenderPass()
	{
		ScopeString<DK_MAX_PATH> renderPassGroupPath = GlobalPath::makeResourceFullPath("RenderPass/RenderPassGroup.xml");

		TiXmlDocument doc;
		if (doc.LoadFile(renderPassGroupPath.c_str()) == false)
			return false;

		TiXmlElement* rootNode = doc.FirstChildElement("RenderPassGroup");
		if (rootNode == nullptr)
			return false;

		RenderModule& renderModule = DuckingEngine::getInstance().GetRenderModuleWritable();
		const TiXmlElement* targetGroup = rootNode->FirstChildElement("RenderTargets");
		if (targetGroup == nullptr || targetGroup->NextSiblingElement("RenderTargets") != nullptr)
			return false;

		for (const TiXmlElement* node = targetGroup->FirstChildElement(); node != nullptr; node = node->NextSiblingElement())
		{
			const char* name = node->Attribute("Name");
			RenderTargetDefinition definition;
			if (StringUtil::strcmp(node->Value(), "RenderTarget") != 0 || name == nullptr || *name == '\0' || parseRenderTarget(*node, definition) == false || renderModule.createRenderTarget(name, DK::move(definition)) == false)
			{
				DK_LOG("Invalid render target definition: %s", name != nullptr ? name : "(unnamed)");
				return false;
			}
		}

		ShaderCompiler shaderCompiler(renderModule.getShaderModel());
		for (TiXmlElement* renderPassNode = rootNode->FirstChildElement(); renderPassNode != nullptr; renderPassNode = renderPassNode->NextSiblingElement())
		{
#if defined(_DK_DEBUG_) == 0
			const char* debugOnly = renderPassNode->Attribute("DebugOnly");
			if (debugOnly != nullptr && StringUtil::strcmp(debugOnly, "True") == 0)
				continue;
#endif
			const char* nodeType = renderPassNode->Value();
			if (renderPassNode == targetGroup || StringUtil::strcmp(nodeType, "RenderPassInstance") == 0)
				continue;
			if (StringUtil::strcmp(nodeType, "RenderPass") != 0)
				return false;

			const char* renderPassName = renderPassNode->Attribute("Name");
			if (renderPassName == nullptr || renderPassName[0] == '\0')
				return false;

			RenderPass::CreateInfo renderPassCreateInfo;
			if (parseRenderPassBinding(*renderPassNode, renderModule, renderPassCreateInfo._binding) == false)
			{
				DK_LOG("Invalid output binding for render pass %s", renderPassName);
				return false;
			}
			for (TiXmlElement* renderPassChildNode = renderPassNode->FirstChildElement(); renderPassChildNode != nullptr; renderPassChildNode = renderPassChildNode->NextSiblingElement())
			{
#if defined(_DK_DEBUG_) == 0
				const char* debugOnly = renderPassChildNode->Attribute("DebugOnly");
				if (debugOnly != nullptr && StringUtil::strcmp(debugOnly, "True") == 0)
					continue;
#endif
				DKString renderPassChildNodeName = renderPassChildNode->Value();
				if (renderPassChildNodeName == "Pipeline")
				{
					const RenderPassBinding& binding = renderPassCreateInfo._binding;
					if (binding._target == nullptr)
						return false;
					Pipeline::CreateInfo pipelineCreateInfo;
					DKString pipelineName = renderPassChildNode->Attribute("Name");
					pipelineCreateInfo._target = binding._target;
					pipelineCreateInfo._primitiveTopologyType = renderPassChildNode->Attribute("PrimitiveTopologyType");
					const char* depthEnable = renderPassChildNode->Attribute("DepthEnable");
					pipelineCreateInfo._depthEnable = depthEnable != nullptr && StringUtil::strcmp(depthEnable, "True") == 0;
					const char* premultipliedAlpha = renderPassChildNode->Attribute("PremultipliedAlpha");
					pipelineCreateInfo._premultipliedAlpha = premultipliedAlpha != nullptr && StringUtil::strcmp(premultipliedAlpha, "True") == 0;
					if (pipelineCreateInfo._depthEnable && binding._target->_definition._depth._format == DXGI_FORMAT_UNKNOWN)
						return false;
					const char* fillMode = renderPassChildNode->Attribute("FillMode");
					pipelineCreateInfo._fillMode = fillMode == nullptr || StringUtil::strcmp(fillMode, "WireFrame") != 0 ? Pipeline::CreateInfo::FillMode::SOLID : Pipeline::CreateInfo::FillMode::WIREFRAME;
					const char* cullMode = renderPassChildNode->Attribute("CullMode");
					pipelineCreateInfo._cullMode = Pipeline::CreateInfo::CullMode::BACK;
					if (cullMode != nullptr)
					{
						if (StringUtil::strcmp(cullMode, "Back") == 0)
						{
							pipelineCreateInfo._cullMode = Pipeline::CreateInfo::CullMode::BACK;
						}
						else if (StringUtil::strcmp(cullMode, "Front") == 0)
						{
							pipelineCreateInfo._cullMode = Pipeline::CreateInfo::CullMode::FRONT;
						}
						else if (StringUtil::strcmp(cullMode, "None") == 0)
						{
							pipelineCreateInfo._cullMode = Pipeline::CreateInfo::CullMode::NONE;
						}
						else
						{
							DK_ASSERT_LOG(false, "Incorrect Pipeline CullMode(%s).", cullMode);
							return false;
						}
					}

					for (TiXmlElement* pipelineChildNode = renderPassChildNode->FirstChildElement(); pipelineChildNode != nullptr; pipelineChildNode = pipelineChildNode->NextSiblingElement())
					{
						if (pipelineChildNode->Type() == 2)	//NODETYPE::TINYXML_COMMENT
							continue;

						DKString pipelineChildNodeName = pipelineChildNode->Value();
						if (pipelineChildNodeName == "Permutation")
							continue;
						if (pipelineChildNodeName == "LayoutInfo")
						{
							for (TiXmlElement* layoutElement = pipelineChildNode->FirstChildElement(); layoutElement != nullptr; layoutElement = layoutElement->NextSiblingElement())
							{
								DKString layoutElementType = layoutElement->Attribute("Type");
								DKString layoutElementName = layoutElement->GetText();
								DK_ASSERT_LOG(layoutElementType.empty() == false, "Type이 비어있으면 안됨");
								if (layoutElementType == "uint4")
									pipelineCreateInfo._layout.push_back({ Pipeline::CreateInfo::LayoutInfo::Type::UINT4, layoutElementName });
								else if (layoutElementType == "float2")
									pipelineCreateInfo._layout.push_back({ Pipeline::CreateInfo::LayoutInfo::Type::FLOAT2, layoutElementName });
								else if (layoutElementType == "float3")
									pipelineCreateInfo._layout.push_back({ Pipeline::CreateInfo::LayoutInfo::Type::FLOAT3, layoutElementName });
								else if (layoutElementType == "float4")
									pipelineCreateInfo._layout.push_back({ Pipeline::CreateInfo::LayoutInfo::Type::FLOAT4, layoutElementName });
								else
								{
									DK_ASSERT_LOG(false, "");
									return false;
								}
							}
						}
						else if (pipelineChildNodeName == "VertexShader")
						{
							pipelineCreateInfo._vertexShaderEntry = pipelineChildNode->Attribute("Entry");
							pipelineCreateInfo._vertexShaderPath = pipelineChildNode->GetText();
						}
						else if (pipelineChildNodeName == "PixelShader")
						{
							pipelineCreateInfo._pixelShaderEntry = pipelineChildNode->Attribute("Entry");
							pipelineCreateInfo._pixelShaderPath = pipelineChildNode->GetText();
						}
						else if (pipelineChildNodeName == "RootConstant")
						{
							if (parseRootConstant32BitParameter(pipelineChildNode, renderPassGroupPath, pipelineCreateInfo) == false)
							{
								return false;
							}
						}
						else
						{
							DK_ASSERT_LOG(false, "지원하지 Pipeline ChildNode입니다. NodeName: %s", pipelineChildNodeName.c_str());
							return false;
						}
					}

					if (appendPipelinePermutations(*renderPassChildNode, pipelineName, pipelineCreateInfo, renderPassCreateInfo) == false)
						return false;
				}
				else if (renderPassChildNodeName == "ComputePipeline")
				{
					Pipeline::CreateInfo pipelineCreateInfo;
					DKString pipelineName = renderPassChildNode->Attribute("Name");

					for (TiXmlElement* pipelineChildNode = renderPassChildNode->FirstChildElement(); pipelineChildNode != nullptr; pipelineChildNode = pipelineChildNode->NextSiblingElement())
					{
						if (pipelineChildNode->Type() == 2)	//NODETYPE::TINYXML_COMMENT
							continue;

						DKString pipelineChildNodeName = pipelineChildNode->Value();
						if (pipelineChildNodeName == "Permutation")
							continue;
						if (pipelineChildNodeName == "Shader")
						{
							pipelineCreateInfo._computeShaderEntry = pipelineChildNode->Attribute("Entry");
							pipelineCreateInfo._computeShaderPath = pipelineChildNode->GetText();
						}
						else if (pipelineChildNodeName == "RootConstant")
						{
							if (parseRootConstant32BitParameter(pipelineChildNode, renderPassGroupPath, pipelineCreateInfo) == false)
							{
								return false;
							}
						}
						else
						{
							DK_ASSERT_LOG(false, "지원하지 ComputePipeline ChildNode입니다. NodeName: %s", pipelineChildNodeName.c_str());
							return false;
						}
					}

					if (appendPipelinePermutations(*renderPassChildNode, pipelineName, pipelineCreateInfo, renderPassCreateInfo) == false)
						return false;
				}
				else if (renderPassChildNodeName == "RaytracingPipeline")
				{
					Pipeline::CreateInfo pipelineCreateInfo;
					DKString pipelineName = renderPassChildNode->Attribute("Name");
#if defined(_DK_DEBUG_)
					pipelineCreateInfo._pipelineName = pipelineName;
#endif
					if (const char* hitGroup = renderPassChildNode->Attribute("HitGroup"))
						pipelineCreateInfo._hitGroupExport = hitGroup;
					const char* configNames[] = { "MaxPayloadSize", "MaxAttributeSize", "MaxTraceRecursionDepth" };
					uint32* configValues[] = { &pipelineCreateInfo._maxPayloadSize, &pipelineCreateInfo._maxAttributeSize, &pipelineCreateInfo._maxTraceRecursionDepth };
					for (uint32 i = 0; i < DK_COUNT_OF(configNames); ++i)
					{
						int value = 0;
						const int result = renderPassChildNode->QueryIntAttribute(configNames[i], &value);
						if (result == TIXML_NO_ATTRIBUTE)
							continue;
						if (result != TIXML_SUCCESS || value < 0)
							return false;
						*configValues[i] = static_cast<uint32>(value);
					}

					for (TiXmlElement* pipelineChildNode = renderPassChildNode->FirstChildElement(); pipelineChildNode != nullptr; pipelineChildNode = pipelineChildNode->NextSiblingElement())
					{
						if (pipelineChildNode->Type() == 2)	//NODETYPE::TINYXML_COMMENT
							continue;

						DKString pipelineChildNodeName = pipelineChildNode->Value();
						if (pipelineChildNodeName == "Permutation")
							continue;
						if (pipelineChildNodeName == "RaygenShader")
						{
							pipelineCreateInfo._raygenEntry = pipelineChildNode->Attribute("Entry");
							pipelineCreateInfo._raygenShaderPath = pipelineChildNode->GetText();
						}
						else if (pipelineChildNodeName == "MissShader")
						{
							pipelineCreateInfo._missEntry = pipelineChildNode->Attribute("Entry");
							pipelineCreateInfo._missShaderPath = pipelineChildNode->GetText();
						}
						else if (pipelineChildNodeName == "ClosestHitShader")
						{
							pipelineCreateInfo._closestEntry = pipelineChildNode->Attribute("Entry");
							pipelineCreateInfo._closestShaderPath = pipelineChildNode->GetText();
						}
						else if (pipelineChildNodeName == "RootConstant")
						{
							if (parseRootConstant32BitParameter(pipelineChildNode, renderPassGroupPath, pipelineCreateInfo) == false)
							{
								return false;
							}
						}
						else
						{
							DK_ASSERT_LOG(false, "지원하지 ComputePipeline ChildNode입니다. NodeName: %s", pipelineChildNodeName.c_str());
							return false;
						}
					}

					if (appendPipelinePermutations(*renderPassChildNode, pipelineName, pipelineCreateInfo, renderPassCreateInfo) == false)
						return false;
				}
				else
				{
					DK_ASSERT_LOG(false, "지원하지 RenderPass ChildNode입니다. NodeName: %s", renderPassChildNodeName.c_str());
					return false;
				}
			}

			if (renderModule.createRenderPass(shaderCompiler, renderPassName, DK::move(renderPassCreateInfo)) == false)
				return false;
		}

		for (const TiXmlElement* instance = rootNode->FirstChildElement("RenderPassInstance"); instance != nullptr; instance = instance->NextSiblingElement("RenderPassInstance"))
		{
			const char* name = instance->Attribute("Name");
			const char* definitionName = instance->Attribute("Pass");
			if (name == nullptr || name[0] == '\0' || definitionName == nullptr || definitionName[0] == '\0')
				return false;

			RenderPassBinding binding;
			if (parseRenderPassBinding(*instance, renderModule, binding) == false || (binding._target == nullptr) || renderModule.createRenderPassInstance(name, definitionName, binding) == false)
			{
				DK_LOG("Invalid render pass instance %s", name);
				return false;
			}
		}

		return true;
	}
	bool SceneRenderer::initialize_createMaterialDefinition()
	{
		ScopeString<DK_MAX_PATH> materialDefinitionFilePath = GlobalPath::makeResourceFullPath(ConstPath::gMaterialDefinition);

		TiXmlDocument materialDefinitionDocument;
		if (materialDefinitionDocument.LoadFile(materialDefinitionFilePath.c_str()) == false)
		{
			DK_ASSERT_LOG(false, "MaterialDefinition XML 파일의 경로가 올바르지 않습니다.");
			return false;
		}

		TiXmlElement* materialDefinitionRootNode = materialDefinitionDocument.RootElement();
		for (TiXmlElement* materialNode = materialDefinitionRootNode->FirstChildElement(); materialNode != nullptr; materialNode = materialNode->NextSiblingElement())
		{
			ScopeString<DK_MAX_BUFFER> materialNodeName = materialNode->Value();
			if (materialNodeName != "Material")
			{
				DK_ASSERT_LOG(false, "MaterialDefinition의 Child중 올바르지 않은 Node가 있습니다.");
				continue;
			}

			ScopeString<DK_MAX_PATH> materialDefinitionPath = GlobalPath::makeResourceFullPath(materialNode->Attribute("Path"));

			TiXmlDocument doc;
			doc.LoadFile(materialDefinitionPath.c_str());
			TiXmlElement* rootNode = doc.FirstChildElement("Material");
			if (rootNode == nullptr)
				return false;

			MaterialDefinition materialDefinition;
			const DKString materialName = rootNode->Attribute("Name");
			materialDefinition.setMaterialName(materialName.c_str());

			using FindResult = DKHashMap<uint64, MaterialDefinition>::iterator;
			FindResult findResult = _materialDefinitionMap.find(StringUtil::hash(materialName));
			if (findResult != _materialDefinitionMap.end())
			{
				DK_ASSERT_LOG(false, "중복된 이름의 MaterialDefinition이 있습니다.");
				return false;
			}

			for (TiXmlNode* parameterNode = rootNode->FirstChild(); parameterNode != nullptr; parameterNode = parameterNode->NextSibling())
			{
				const char* name = parameterNode->ToElement()->Attribute("Name");
				const char* typeRaw = parameterNode->ToElement()->Attribute("Type");
				const MaterialParameterType type = convertStringToEnum(typeRaw);
				const char* value = parameterNode->ToElement()->GetText();

				MaterialParameterDefinition parameterDefinition;
				parameterDefinition.setName(name);
				parameterDefinition._type = type;
				switch (type)
				{
				case MaterialParameterType::FLOAT:
				{
					parameterDefinition._value = value;
				}
				break;
				case MaterialParameterType::TEXTURE:
					if (value != nullptr)
						parameterDefinition._value = value;
					break;
				default:
					DK_ASSERT_LOG(false, "지원하지 않는 MaterialParameterDefinition Type입니다.");
					break;
				}

				materialDefinition._parameters.push_back(DK::move(parameterDefinition));
			}

			using InsertResult = DKPair<DKHashMap<uint64, MaterialDefinition>::iterator, bool>;
			InsertResult insertResult = _materialDefinitionMap.insert(DKPair<uint64, MaterialDefinition>(StringUtil::registerHash(materialName), DK::move(materialDefinition)));
			if (insertResult.second == false)
			{
				DK_ASSERT_LOG(false, "HashMap Insert 실패!");
				return false;
			}
		}

		return true;
	}
	bool SceneRenderer::initialize_createSceneConstantBuffer()
	{
		DK_ASSERT_LOG(Camera::gMainCamera != nullptr, "MainCamera가 먼저 생성되어야합니다.");

		RenderModule& renderModule = DuckingEngine::getInstance().GetRenderModuleWritable();

		_sceneConstantBuffer = renderModule.createConstantBuffer(sizeof(SceneConstantBuffer), DK_DEBUG_NAME(L"SceneConstantBuffer"));
		// 공용 파이프라인에 항상 바인딩하며 120Hz에서 약 0.25초 분량을 재할당 없이 담는다.
		constexpr uint32 initialSampleCount = 32;
		_ribbonUpload.resize(initialSampleCount);
		_ribbonSampleBuffer = renderModule.createUploadBuffer(sizeof(RibbonSample) * initialSampleCount, DK_DEBUG_NAME(L"RibbonSamples"));
		if (_ribbonSampleBuffer == nullptr)
			return false;

		_cloudConstantBuffer = renderModule.createConstantBuffer(sizeof(CloudConstantBuffer), DK_DEBUG_NAME(L"CloudConstantBuffer"));
		_cloudNoise = renderModule.createTexture3D(DK_DEBUG_NAME("CloudNoise"), DK_CLOUD_NOISE_SIZE, DK_CLOUD_NOISE_SIZE, DK_CLOUD_NOISE_SIZE, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, true, true);
		_cloudWeather = renderModule.createTexture(DK_DEBUG_NAME("CloudWeather"), DK_CLOUD_WEATHER_SIZE, DK_CLOUD_WEATHER_SIZE, nullptr, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, true, true);
		_cloudShadow = renderModule.createTexture(DK_DEBUG_NAME("CloudShadow"), DK_CLOUD_SHADOW_SIZE, DK_CLOUD_SHADOW_SIZE, nullptr, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, true, true);
		if (_cloudConstantBuffer == nullptr || _cloudNoise == nullptr || _cloudWeather == nullptr || _cloudShadow == nullptr)
			return false;

		_cloudConstantBufferData._cloudNoiseIndex = _cloudNoise->getSRV();
		_cloudConstantBufferData._cloudWeatherIndex = _cloudWeather->getSRV();
		_cloudConstantBufferData._cloudShadowIndex = _cloudShadow->getSRV();

		_atmosphereConstantBuffer = renderModule.createConstantBuffer(sizeof(AtmosphereConstantBuffer), DK_DEBUG_NAME(L"AtmosphereConstantBuffer"));
		_atmosphereTransmittanceLut = renderModule.createTexture(DK_DEBUG_NAME("AtmosphereTransmittanceLut"), kAtmosphereLutWidth, kAtmosphereLutHeight, nullptr, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, true, true);
		if (_atmosphereTransmittanceLut == nullptr)
			return false;

		for (uint32 i = 0; i < DK_COUNT_OF(_multipleScatteringLut); ++i)
		{
			_multipleScatteringLut[i] = renderModule.createTexture(DK_DEBUG_NAME(i == 0 ? "AtmosphereMultipleScattering0" : "AtmosphereMultipleScattering1"), ATMOSPHERE_MULTIPLESCATTERING_WIDTH, ATMOSPHERE_MULTIPLESCATTERING_HEIGHT, nullptr, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, true, true);
			if (_multipleScatteringLut[i] == nullptr)
				return false;
		}

		_skyRadiance = renderModule.createTexture(DK_DEBUG_NAME("AtmosphereSkyRadiance"), SKY_WIDTH, SKY_HEIGHT, nullptr, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, true, true);
		if (_skyRadiance == nullptr)
			return false;
		_skyFiltered = renderModule.createTexture(DK_DEBUG_NAME("AtmosphereSkyFiltered"), SKY_WIDTH, SKY_HEIGHT * SKY_BANDS, nullptr, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, true, true);
		if (_skyFiltered == nullptr)
			return false;

        _surfaceBounce = renderModule.createTexture(DK_DEBUG_NAME("Atmosphere surface bounce field"), SURFACE_BOUNCE_GRID * SURFACE_BOUNCE_GRID, SURFACE_BOUNCE_GRID, nullptr, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, true, true);
        if (_surfaceBounce == nullptr)
			return false;

		_ambientOcclusionConstantBuffer = renderModule.createConstantBuffer(sizeof(AmbientOcclusionConstantBuffer), DK_DEBUG_NAME(L"AmbientOcclusionConstantBuffer"));
		if (_ambientOcclusionConstantBuffer == nullptr)
			return false;

		_shadowCascadeConstantBuffer = renderModule.createConstantBuffer(sizeof(ShadowCascadeConstantBuffer), DK_DEBUG_NAME(L"ShadowCascadeConstantBuffer"));
		if (_shadowCascadeConstantBuffer == nullptr)
			return false;

		for (IBufferRef& sceneConstantBuffer : _shadowCascadeSceneConstantBuffers)
		{
			sceneConstantBuffer = renderModule.createConstantBuffer(sizeof(SceneConstantBuffer), DK_DEBUG_NAME(L"ShadowCascadeSceneConstants"));
			if (sceneConstantBuffer == nullptr)
				return false;
		}

		AtmosphereConstantBuffer& surface = _atmosphereConstantBufferData;
		surface._transmittanceLutIndex = _atmosphereTransmittanceLut->getSRV();
        surface._multipleScatteringLutIndex = _multipleScatteringLut[0]->getSRV();
        surface._skyRadianceIndex = _skyRadiance->getSRV();
        surface._skyFilteredIndex = _skyFiltered->getSRV();
        surface._surfaceBounceIndex = _surfaceBounce->getSRV();

		return true;
	}

	const MaterialDefinition* SceneRenderer::getMaterialDefinition(uint64 materialNameHash) const
	{
		using FindResult = DKHashMap<uint64, MaterialDefinition>::const_iterator;
		FindResult findResult = _materialDefinitionMap.find(materialNameHash);
		if (findResult == _materialDefinitionMap.end())
			return nullptr;

		return &findResult->second;
	}

	void SceneRenderer::updateAtmosphereCamera(Camera& camera) const noexcept
	{
		const AtmosphereConstantBuffer& atmosphere = _atmosphereConstantBufferData;
		const float3 center(atmosphere._planetCentre[0], atmosphere._planetCentre[1], atmosphere._planetCentre[2]);
		const Transform& transform = camera.get_worldTransform();
		const float3 position = transform.get_translation();
		const double x = static_cast<double>(position.x) - center.x;
		const double y = static_cast<double>(position.y) - center.y;
		const double z = static_cast<double>(position.z) - center.z;
		const double distance = std::sqrt(x * x + y * y + z * z);
		// The density reference sphere is not a collision surface.
		// Keep camera controls positive even inside that radius.
		const float altitude = static_cast<float>(std::max(distance - atmosphere._densityReferenceRadius, 0.0));
		camera.setMoveSpeed(Math::clamp(altitude * 0.2f, 5.0f, 2000000.0f));
		camera.setClipPlaneDistances(Math::max(0.1f, altitude * 0.00001f));
	}
	void SceneRenderer::prepareShaderData(const float deltaTime) noexcept
	{
#if defined(_DK_DEBUG_)
        _atmosphereConstantBufferData.validate();
#endif
		const float3 cameraPosition = Camera::gMainCamera->get_worldTransform().get_translation();
		const DKArray<double, 3>& preciseCamera = Camera::gMainCamera->getWorldPosition();
		DuckingEngine::getInstance().getSceneManagerWritable().prepareTerrainStreaming(preciseCamera[0], preciseCamera[2], deltaTime);

		const AtmosphereConstantBuffer& atmosphere = _atmosphereConstantBufferData;
		const float3 planetCenter(atmosphere._planetCentre[0], atmosphere._planetCentre[1], atmosphere._planetCentre[2]);
		const double dx = static_cast<double>(cameraPosition.x) - planetCenter.x;
		const double dy = static_cast<double>(cameraPosition.y) - planetCenter.y;
		const double dz = static_cast<double>(cameraPosition.z) - planetCenter.z;
		_atmosphereConstantBufferData._cameraAltitude = static_cast<float>(std::sqrt(dx * dx + dy * dy + dz * dz) - atmosphere._densityReferenceRadius);

        // The demo geometry has its own world-space region, independent of atmospheric radii.
        const double gx = double(cameraPosition.x) - _localGeometryCentre.x;
        const double gy = double(cameraPosition.y) - _localGeometryCentre.y;
        const double gz = double(cameraPosition.z) - _localGeometryCentre.z;
        SceneManager::Terrain& terrain = DuckingEngine::getInstance().getSceneManagerWritable().getTerrainWritable();
        const TerrainStreamingConstants& terrainBounds = terrain._streamingConstants;
        const double terrainLocalX = preciseCamera[0] - terrainBounds._terrainOriginWorldX;
        const double terrainLocalZ = preciseCamera[2] - terrainBounds._terrainOriginWorldZ;
        const double terrainX = terrainLocalX - std::clamp(terrainLocalX, double(terrainBounds._terrainMinimumSampleX) * terrainBounds._terrainSampleWorldSpacing, (double(terrainBounds._terrainMinimumSampleX) + terrainBounds._terrainCellCountX) * terrainBounds._terrainSampleWorldSpacing);
        const double terrainZ = terrainLocalZ - std::clamp(terrainLocalZ, double(terrainBounds._terrainMinimumSampleZ) * terrainBounds._terrainSampleWorldSpacing, (double(terrainBounds._terrainMinimumSampleZ) + terrainBounds._terrainCellCountZ) * terrainBounds._terrainSampleWorldSpacing);
        const double terrainY = preciseCamera[1] - std::clamp(preciseCamera[1], double(terrainBounds._terrainBaseWorldHeight), double(terrainBounds._terrainBaseWorldHeight + terrainBounds._terrainWorldHeightRange));
        const double terrainRadius = double(SceneManager::Terrain::PATCH_CELL_COUNT_PER_SIDE * 2u) * SceneManager::Terrain::BASE_VERTEX_SPACING * (1u << (SceneManager::Terrain::NUM_CLIPMAP_LEVELS - 1u));
        const bool nearTerrain = terrainBounds._terrainCellCountX > 0 && terrainX * terrainX + terrainY * terrainY + terrainZ * terrainZ < terrainRadius * terrainRadius;
        _renderLocalScene = nearTerrain || gx * gx + gy * gy + gz * gz < double(_localGeometryRadius) * _localGeometryRadius;
#if defined(USE_IMGUI)
        _renderLocalScene = _localGeometryEnabled && _renderLocalScene;
#endif

		// Upload Scene ConstantBuffer
		{
			_sceneConstantBufferData._frameIndex = RenderModule::kCurrentFrameIndex;
			_sceneConstantBufferData._resolution[0] = RenderModule::kWidth;
			_sceneConstantBufferData._resolution[1] = RenderModule::kHeight;
			_sceneConstantBufferData._time += deltaTime;
			_sceneConstantBufferData._nearDistance = Camera::gMainCamera->getNearPlaneDistance();
			_sceneConstantBufferData._rngState = static_cast<uint32>(gen());

			_cloudConstantBufferData._cloudPreviousCameraWorldMatrix = _sceneConstantBufferData._cameraWorldMatrix;
			Camera::gMainCamera->get_worldTransform().tofloat4x4(_sceneConstantBufferData._cameraWorldMatrix);
			Camera::gMainCamera->getCameraWorldMatrix(_sceneConstantBufferData._cameraWorldMatrixInv);
			Camera::gMainCamera->getCameraProjectionMatrix(_sceneConstantBufferData._cameraProjectionMatrix);
			_sceneConstantBuffer->upload(&_sceneConstantBufferData);

			const float sunAngle = atmosphere._sunDegree * Math::kToRadian;
			const float3 lightDirection(0, -Math::sin(sunAngle), -Math::cos(sunAngle));
			const bool shadowCascadesEnabled = _renderLocalScene && (_shadowCascadeConstantBufferData._shadowStrength > 0.0f || atmosphere._surfaceBounceStrength > 0.0f);
			prepareShadowCascades(cameraPosition, lightDirection, shadowCascadesEnabled);

			_ambientOcclusionConstantBufferData._canopyMap = DuckingEngine::getInstance().GetSceneObjectManager().getCanopyMapConstants();
			AmbientOcclusionConstantBuffer ambientOcclusion = _ambientOcclusionConstantBufferData;
			if (_renderLocalScene == false || ambientOcclusion._canopyMap._maximumOpticalDepth <= 0.0f)
				ambientOcclusion._canopyOcclusionEnabled = 0u;
			_ambientOcclusionConstantBuffer->upload(&ambientOcclusion);
		}

		{
			// The last ping-pong output is determined by the number of scattering passes.
            const uint32 passes = atmosphere._multipleScatteringMaxOrder > 1u ? atmosphere._multipleScatteringMaxOrder - 1u : 0u;
            _atmosphereConstantBufferData._multipleScatteringLutIndex = _multipleScatteringLut[passes ? (passes - 1u) & 1u : 0u]->getSRV();
            AtmosphereConstantBuffer relativeAtmosphere = _atmosphereConstantBufferData;
			relativeAtmosphere._planetCentre[0] = static_cast<float>(-dx);
			relativeAtmosphere._planetCentre[1] = static_cast<float>(-dy);
			relativeAtmosphere._planetCentre[2] = static_cast<float>(-dz);
			_atmosphereConstantBuffer->upload(&relativeAtmosphere);
			const uint32 cloudShadowEnabled = _cloudConstantBufferData._cloudEnabled != 0u && atmosphere._sunIrradiance > 0.0f && _cloudConstantBufferData._cloudCoverage > 0.0f
				&& atmosphere._atmosphereRadius - atmosphere._densityReferenceRadius > _cloudConstantBufferData._cloudBaseHeight ? 1u : 0u;
			if (_cloudConstantBufferData._cloudShadowEnabled != cloudShadowEnabled)
				_surfaceTransportValid = false;
			_cloudConstantBufferData._cloudShadowEnabled = cloudShadowEnabled;
			// 구름 하늘을 시간 누적할 때는 해상도가 바뀌면 이전 결과를 버리고 절반 해상도 텍스처를 다시 만든다.
			if (_cloudConstantBufferData._cloudTemporalEnabled != 0u)
			{
				const uint32 skyWidth = (RenderModule::kWidth + 1u) / 2u;
				const uint32 skyHeight = (RenderModule::kHeight + 1u) / 2u;
				if (skyWidth != _cloudConstantBufferData._cloudSkyResolution[0] || skyHeight != _cloudConstantBufferData._cloudSkyResolution[1])
				{
					const bool created = createCloudSkyTextures(DuckingEngine::getInstance().GetRenderModuleWritable(), skyWidth, skyHeight);
					DK_ASSERT_LOG(created, "Failed to create cloud sky textures");
					_cloudConstantBufferData._cloudSkyResolution[0] = skyWidth;
					_cloudConstantBufferData._cloudSkyResolution[1] = skyHeight;
					_cloudConstantBufferData._cloudHistoryValid = 0u;
				}
			}
			++_cloudConstantBufferData._cloudFrameCounter;
#if defined(_DK_DEBUG_)
			_cloudConstantBufferData.validate();
#endif
			_cloudConstantBuffer->upload(&_cloudConstantBufferData);
		}

		// Upload Ocean ConstantBuffer
		if (_renderLocalScene)
		{
			SceneManager& sceneManager = DuckingEngine::getInstance().getSceneManagerWritable();
			SceneManager::Ocean& ocean = sceneManager.getOceanWritable();

			/*
				A       = 파도 에너지 (amplitude scale)		// 잔잔한 바다: A = 0.0002, 일반 해양: A = 0.0005, 폭풍: A = 0.001
				L       = 바람 영향 길이 스케일				// V² / g == (length(windDir))^2 / g
				N       = FFT 해상도						// 256 표준, 512 고품질
				Length  = 타일 물리 크기 (meters)			// 256 or 512, cascade시엔 64 / 256 / 512로
				WindDir = 바람 방향 + 세기
			*/
			// N과 L의 관계 : grid spacing = Length / N, 위 예제는 1m당 fft grid tile이 하나라는 건가? (AAA에서는 0.5m~2m를 유지)
			static float2 windDir = float2(20, 20);	//약한 바람	5–10, 일반 바다 10–20, 거친 바다 20–30, 폭풍 30–50
			static float waveEnergy = 0.0005f;
			static float g = 9.81f;
			const float windLength = windDir.length();
			const float time = _sceneConstantBufferData._time;
			const float A = waveEnergy;
			const float L = windLength * windLength / g;

			ITextureRef sourceTexture = ocean._ht[ocean._currentReadTextureIndex * kFrameCount];

			OceanParams params(
				time, g, windDir, ocean._heightScale, A, L,
				ocean._h0[0]->getSRV(), ocean._h0[0]->getUAV(),
				sourceTexture->getUAV(),
				ocean._height[ocean._currentReadTextureIndex]->getSRV(), ocean._height[ocean._currentReadTextureIndex]->getUAV(),
				ocean._normal[ocean._currentReadTextureIndex]->getSRV(), ocean._normal[ocean._currentReadTextureIndex]->getUAV()
			);
			ocean._initialSpectrumConstantBuffer->upload(&params);
		}

		// Upload Terrain CBuffer
		if (_renderLocalScene && terrain.hasGrid() == false)
		{
			const TerrainStreamingConstants& streaming = terrain._streamingConstants;
			const float2 cameraLocalXZ(streaming._terrainCameraLocalX, streaming._terrainCameraLocalZ);

			const float vertexScale = SceneManager::Terrain::BASE_VERTEX_SPACING;
			constexpr const uint32 morphCells = 4; // 현재 레벨 정점 간격을 기준으로 한 전환 영역의 폭.
			static_assert(morphCells > 0);
			static_assert(morphCells <= SceneManager::Terrain::PATCH_CELL_COUNT_PER_SIDE - 2);	// 부모의 안쪽 경계가 부모 자신의 모핑 영역에 들어가지 않게 제한한다.

            const double cameraAnchorWorldX = streaming._terrainOriginWorldX + double(streaming._terrainCameraAnchorSampleX) * streaming._terrainSampleWorldSpacing;
            const double cameraAnchorWorldZ = streaming._terrainOriginWorldZ + double(streaming._terrainCameraAnchorSampleZ) * streaming._terrainSampleWorldSpacing;

			// 카메리 위치를 월드 원점 기준의 각 Level Scale 격자에 맞춘 뒤, Anchor 상대 좌표로 돌려주는 함수
			const DKFunction<float2(float)> snapTerrainGrid = [&](float spacing)->float2
				{
					const double x = std::floor((cameraAnchorWorldX + double(cameraLocalXZ.x)) / spacing) * spacing - cameraAnchorWorldX;
					const double z = std::floor((cameraAnchorWorldZ + double(cameraLocalXZ.y)) / spacing) * spacing - cameraAnchorWorldZ;
					return float2(static_cast<float>(x), static_cast<float>(z));
				};

			uint32 bufferIndex = 0;
			const DKFunction<void(uint32, uint32, float2, uint32)> uploadPatch = [&](const uint32 level, const uint32 type, const float2 patchOrigin, const uint32 rotation)
				{
					const float spacing = static_cast<float>(1u << level) * vertexScale;
					const float parentSpacing = spacing * 2.0f;
					const float2 parentOriginRelativeWorldXZ = snapTerrainGrid(parentSpacing);

					// 현재 Clipmap 배치에서 실제 외곽 경계는 카메라로부터 각 축 방향으로 최소 2*T*spacing만큼 떨어져 있다.
					const float morphEnd = 2.0f * static_cast<float>(SceneManager::Terrain::PATCH_CELL_COUNT_PER_SIDE) * spacing;
					const float morphStart = morphEnd - static_cast<float>(morphCells) * spacing;

					TerrainMeshConstantBuffer cb{};
					cb._baseXY_scale_rotate = float4( patchOrigin.x, patchOrigin.y, spacing, static_cast<float>(rotation));
					cb._morphCenter_start_end = float4( cameraLocalXZ.x, cameraLocalXZ.y, morphStart, morphEnd);
					cb._parentOriginRelativeWorldXZ = parentOriginRelativeWorldXZ;
					cb._type = type;
					cb._level = level;
					cb._hasParent = (level + 1u < SceneManager::Terrain::NUM_CLIPMAP_LEVELS) ? 1u : 0u;
					DK_ASSERT_LOG(bufferIndex < terrain._terrainConstantBuffer.size(), "Clipmap constant buffer count mismatch.");
					terrain._terrainConstantBuffer[bufferIndex++]->upload(&cb);
				};

			// Draw Cross
			uploadPatch(0u, 0u, snapTerrainGrid(vertexScale), 0u);

			for (uint32 level = 0; level < SceneManager::Terrain::NUM_CLIPMAP_LEVELS; ++level)
			{
				const float spacing = static_cast<float>(1u << level) * vertexScale;
				const float gridScale = static_cast<float>(SceneManager::Terrain::PATCH_CELL_COUNT_PER_SIDE) * spacing;
				const float2 snappedCameraPos = snapTerrainGrid(spacing);
				const float2 base = snappedCameraPos - gridScale * 2.0f;

				// Patch
				for (uint32 x = 0; x < 4; ++x)
				{
					for (uint32 y = 0; y < 4; ++y)
					{
						if (level != 0 && (x == 1 || x == 2) && (y == 1 || y == 2))
							continue;

						const float2 fill(x >= 2 ? spacing : 0.0f, y >= 2 ? spacing : 0.0f);
						const float2 patchOrigin = base + float2(x, y) * gridScale + fill;
						uploadPatch(level, 1u, patchOrigin, 0u);
					}
				}

				// Filler: 현재 코드에서는 Filter라는 이름을 사용한다.
				uploadPatch(level, 2u, snappedCameraPos, 0u);

				const float2 parentOriginRelativeWorldXZ = snapTerrainGrid(spacing * 2.0f);

				// Seam: 부모가 있는 레벨만 생성한다.
				if (level + 1u < SceneManager::Terrain::NUM_CLIPMAP_LEVELS)
				{
					const float2 seamOrigin = parentOriginRelativeWorldXZ - gridScale * 2.0f;
					uploadPatch(level, 3u, seamOrigin, 0u);
				}

				// Trim
				if ((level + 1) < SceneManager::Terrain::NUM_CLIPMAP_LEVELS)
				{
					const float2 d = cameraLocalXZ - parentOriginRelativeWorldXZ;
					const uint32 rotation = (d.x < spacing ? 2u : 0u) | (d.y < spacing ? 1u : 0u);
					const float2 trimOrigin = snappedCameraPos + float2(spacing * 0.5f, spacing * 0.5f);
					uploadPatch(level, 4u, trimOrigin, rotation);
				}
			}
		}

		// Upload SceneObject
		for (const SceneObject& sceneObject : DuckingEngine::getInstance().GetSceneObjectManager().getSceneObjects())
		{
			if (sceneObject._sceneObjectConstantBuffer == nullptr)
				continue;

			SceneObjectConstantBuffer sceneObjectConstantBufferData;
			sceneObject.get_worldTransform().tofloat4x4(sceneObjectConstantBufferData._worldMatrix);
			sceneObject._sceneObjectConstantBuffer->upload(&sceneObjectConstantBufferData);
		}

		// Render SkinnedMesh SceneObject
		for (const SceneObject& sceneObject : DuckingEngine::getInstance().GetSceneObjectManager().getCharacterSceneObjects())
		{
			if (sceneObject._sceneObjectConstantBuffer == nullptr)
				continue;

			SceneObjectConstantBuffer sceneObjectConstantBufferData;
			sceneObject.get_worldTransform().tofloat4x4(sceneObjectConstantBufferData._worldMatrix);
			sceneObject._sceneObjectConstantBuffer->upload(&sceneObjectConstantBufferData);

			uint32 componentCount = static_cast<uint32>(sceneObject.getComponents().size());
			for (uint32 i = 0; i < componentCount; ++i)
			{
				// #todo- component 완전 개편 필요해보임.
				// for문이 아니라 unity, unreal에서는 GetComponent<T>가 어떻게 작동하는지 보고 개편할 것
				// 참고링크: https://stackoverflow.com/questions/44105058/implementing-component-system-from-unity-in-c
				const SkinnedMeshComponent* skinnedMeshComponent = static_cast<const SkinnedMeshComponent*>(sceneObject.getComponents()[i].get());

				if (skinnedMeshComponent == nullptr || skinnedMeshComponent->_currentAnimationBufferCS == nullptr)
					continue;

				skinnedMeshComponent->_currentAnimationBufferCS->upload(&skinnedMeshComponent->_skeletonConstantBufferData);
			}
		}

#ifdef _DK_DEBUG_
		EditorDebugDrawManager& debugDrawManager = EditorDebugDrawManager::getSingleton();
		debugDrawManager.prepareShaderData();
#endif
	}

#if defined(USE_IMGUI)
	// Consistent label/value columns, including multi-component editors.
	template<typename DrawControl>
	void InspectorProperty(const char* label, DrawControl drawControl)
	{
		ImGui::PushID(label);
		if (ImGui::BeginTable("Property", 2, ImGuiTableFlags_SizingStretchProp))
		{
			ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch, 0.46f);
			ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.54f);
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::AlignTextToFramePadding();
			ImGui::TextWrapped("%s", label);
			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			drawControl();
			ImGui::EndTable();
		}
		ImGui::PopID();
	}

	template<typename Enum>
	bool EnumCombo(const char* label, Enum& value, const char* const* names, int count)
	{
		int current = static_cast<int>(value);
		if (ImGui::Combo(label, &current, names, count))
		{
			value = static_cast<Enum>(current);
			return true;
		}

		return false;
	}
	void SceneRenderer::drawStatsOverlay(const float deltaTime, const float positionY) noexcept
	{
		const DKArray<double, 3> cameraPositionWorld = Camera::gMainCamera->getWorldPosition();
		DKOptional<double> cameraSpeed;
		if (_previousStatsCameraPositionWorld.has_value() && deltaTime > 0.0f)
		{
			const double dx = cameraPositionWorld[0] - _previousStatsCameraPositionWorld.value()[0];
			const double dy = cameraPositionWorld[1] - _previousStatsCameraPositionWorld.value()[1];
			const double dz = cameraPositionWorld[2] - _previousStatsCameraPositionWorld.value()[2];
			cameraSpeed = std::sqrt(dx * dx + dy * dy + dz * dz) / deltaTime;
		}
		_previousStatsCameraPositionWorld = cameraPositionWorld;

		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const ImGuiStyle& style = ImGui::GetStyle();
		// DPI 설정과 무관하게 화면 높이에 비례한 크기(높이 1080 기준 32px)로 고정한다.
		const float fontPixelSize = viewport->Size.y * 32.0f / 1080.0f;
		ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + fontPixelSize * 0.75f, positionY));
		ImGui::SetNextWindowViewport(viewport->ID);
		ImGui::SetNextWindowBgAlpha(0.6f);
		ImGui::PushFont(nullptr, fontPixelSize / (style.FontScaleMain * style.FontScaleDpi));
		const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoDocking;
		if (ImGui::Begin("##StatsOverlay", nullptr, flags))
		{
			// 기본 글꼴은 고정폭이므로 자릿수 폭을 맞추면 값이 흔들리지 않는다.
			ImGui::Text("%-18s%8.1f ms", "Frame", 1000.0f / ImGui::GetIO().Framerate);

			const double gpuFrameMs = DuckingEngine::getInstance().GetRenderModuleWritable().getGpuFrameMilliseconds();
			if (gpuFrameMs >= 0.0)
				ImGui::Text("%-18s%8.1f ms", "GPU frame", gpuFrameMs);
			else
				ImGui::Text("%-18s%8s ms", "GPU frame", "--");

			SceneManager::Terrain& terrain = DuckingEngine::getInstance().getSceneManagerWritable().getTerrainWritable();
			if (terrain._streamingBuffer != nullptr)
			{
				const RenderModule& renderModule = DuckingEngine::getInstance().GetRenderModuleWritable();
				const DKArray<ITexture*, 5> cacheTextures = { terrain._heightCache.get(), terrain._normalCache.get(), terrain._pageTable.get(), terrain._overviewHeightAtlas.get(), terrain._overviewNormalAtlas.get() };
				uint64 cacheByteCount = 0;
				for (ITexture* texture : cacheTextures)
					cacheByteCount += renderModule.getAllocationByteCount(*texture);

				ImGui::Text("%-18s%8.1f MiB", "Terrain GPU cache", cacheByteCount / (1024.0 * 1024.0));
				ImGui::Text("%-18s%8u", "Tiles resident", terrain._residentTileCount);
				ImGui::Text("%-18s%8u", "Tiles pending", terrain._pendingTileCount);
			}

			ImGui::Text("%-18s%8.0f m", "Altitude (Y)", cameraPositionWorld[1]);
			if (cameraSpeed.has_value())
				ImGui::Text("%-18s%8.0f m/s", "Speed", cameraSpeed.value());
			else
				ImGui::Text("%-18s%8s m/s", "Speed", "--");
		}
		ImGui::End();
		ImGui::PopFont();
	}
	void SceneRenderer::renderUI(const float deltaTime) noexcept
	{
		RenderModule& renderModule = DuckingEngine::getInstance().GetRenderModuleWritable();

#if defined(_DK_DEBUG_)
		static bool gIsReload = false;
		static const char* shaderReloadStatus = nullptr;
		if (gIsReload)
		{
			DKHashSet<const RenderPass*> changedPasses;
			if (renderModule.reloadShader(changedPasses))
			{
				shaderReloadStatus = changedPasses.empty() ? "No pipeline changes" : "Shaders reloaded";
				const bool cloudNoiseChanged = changedPasses.count(_cloudNoisePass) != 0;
				const bool cloudShadowsChanged = cloudNoiseChanged || changedPasses.count(_cloudShadowPass) != 0;
				const bool transmittanceChanged = changedPasses.count(_transmittancePass) != 0;
				const bool multipleScatteringChanged = transmittanceChanged || changedPasses.count(_multipleScatteringPass) != 0;
				const bool surfaceTransportChanged = cloudShadowsChanged || transmittanceChanged || changedPasses.count(_surfaceBouncePass) != 0 || changedPasses.count(_mainGeometryPass) != 0;

				if (cloudNoiseChanged)
					_cloudNoiseValid = false;
				if (transmittanceChanged)
					_atmosphereLutValid = false;
				if (multipleScatteringChanged)
					_multipleScatteringValid = false;
				if (surfaceTransportChanged)
					_surfaceTransportValid = false;
				if (multipleScatteringChanged || surfaceTransportChanged || changedPasses.count(_skyLightingPass) != 0)
					_skyLightingValid = false;
				if (changedPasses.count(_oceanPass) != 0)
					_oceanInitialSpectrumValid = false;
			}
			else
				shaderReloadStatus = "Shader reload failed. See debug output.";
			gIsReload = false;
		}
#endif
		ImGui_ImplWin32_NewFrame();
		ImGui_ImplDX12_NewFrame();
		ImGui::NewFrame();

		static bool showUI = true;
		static bool showSettings = false;
		static bool resetSettingsLayout = false;
		if (ImGui::IsKeyPressed(ImGuiKey_F1, false))
			showUI = showUI == false;
		if (ImGui::IsKeyPressed(ImGuiKey_F2, false))
		{
			// 피격 판정 없이도 플레이 카메라 정면 4m에서 패링을 미리 본다.
			const Transform& camera = Camera::gMainCamera->get_worldTransform();
			playHitEffect(camera.get_translation() + float3(0, 0, 4.0f) * camera.get_rotation());
		}
		if (ImGui::IsKeyPressed(ImGuiKey_F3, false))
		{
			// 카메라 앞 5m를 기준으로 작은 테스트 지형에서도 먼지가 퍼질 여유를 둔다.
			const Transform& camera = Camera::gMainCamera->get_worldTransform();
			float3 positionWorld = camera.get_translation() + float3(0, 0, 5.0f) * camera.get_rotation();
			const TerrainStreamingConstants& terrain = DuckingEngine::getInstance().getSceneManagerWritable().getTerrainWritable()._streamingConstants;
			const auto previewCoordinate = [&terrain](float coordinate, float origin, int32 minimumSample, uint32 cellCount)
			{
				const float minimum = origin + minimumSample * terrain._terrainSampleWorldSpacing;
				const float size = cellCount * terrain._terrainSampleWorldSpacing;
				const float margin = Math::min(2.0f, size * 0.5f);
				return Math::clamp(coordinate, minimum + margin, minimum + size - margin);
			};
			positionWorld.x = previewCoordinate(positionWorld.x, terrain._terrainOriginWorldX, terrain._terrainMinimumSampleX, terrain._terrainCellCountX);
			positionWorld.z = previewCoordinate(positionWorld.z, terrain._terrainOriginWorldZ, terrain._terrainMinimumSampleZ, terrain._terrainCellCountZ);
			positionWorld.y = terrain._terrainBaseWorldHeight;
			playEffect("Effect/LandingDust.xml", positionWorld);
		}
		if (ImGui::IsKeyPressed(ImGuiKey_F4, false))
		{
			// 미리보기는 카메라 앞 4m에서 우측 위로 퍼지도록 방향을 고정한다.
			const Transform& camera = Camera::gMainCamera->get_worldTransform();
			playEffect("Effect/Blood.xml", camera.get_translation() + float3(0, 0, 4.0f) * camera.get_rotation(), float3(1.0f, 0.45f, 0.0f) * camera.get_rotation());
		}
		if (ImGui::IsKeyPressed(ImGuiKey_F5, false))
		{
			_ribbonPreviewCamera = Camera::gMainCamera->get_worldTransform();
			_ribbonPreviewSeconds = 0.0f;
			_ribbonPreviewSampleIndex = 0;
		}

		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		// Transparent central node keeps the rendered scene visible and interactive.
		ImGui::DockSpaceOverViewport(0, viewport, ImGuiDockNodeFlags_PassthruCentralNode | (showUI ? ImGuiDockNodeFlags_None : ImGuiDockNodeFlags_KeepAliveOnly));

		const float uiScale = ImGui::GetFontSize() / 15.0f;
		const float margin = 12.0f * uiScale;
		float toolbarHeight = ImGui::GetFrameHeight() + 16.0f;
		if (showUI)
		{
			ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + margin, viewport->WorkPos.y + margin));
			ImGui::SetNextWindowViewport(viewport->ID);
			ImGui::SetNextWindowBgAlpha(0.90f);
			const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoDocking;
			if (ImGui::Begin("Renderer status", nullptr, flags))
			{
				if (ImGui::Button(showSettings ? "Close inspector" : "Inspector"))
					showSettings = showSettings == false;

				ImGui::SameLine();
				const float fps = ImGui::GetIO().Framerate;
				ImGui::TextDisabled("%.0f fps", fps);
				ImGui::SetItemTooltip("Frame time: %.2f ms", fps > 0.0f ? 1000.0f / fps : 0.0f);

				ImGui::SameLine();
				if (ImGui::Button("..."))
					ImGui::OpenPopup("View options");
				if (ImGui::BeginPopup("View options"))
				{
					if (ImGui::MenuItem("Bring inspector back"))
					{
						showSettings = true;
						resetSettingsLayout = true;
					}
					if (ImGui::MenuItem("Hide interface", "F1"))
						showUI = false;
					ImGui::EndPopup();
				}

				toolbarHeight = ImGui::GetWindowHeight();
			}
			ImGui::End();
		}
		if (showUI && _statsOverlayEnabled)
			drawStatsOverlay(deltaTime, viewport->WorkPos.y + margin * 2.0f + toolbarHeight);
		else
			_previousStatsCameraPositionWorld.reset();
		if (showUI && showSettings)
		{
			// Seed a default layout once; allow moving to other OS windows and persist it.
			const float width = Math::min(400.0f * uiScale, Math::max(1.0f, viewport->WorkSize.x - margin * 2.0f));
			const float top = margin * 2.0f + toolbarHeight;
			const float height = Math::min(460.0f * uiScale, Math::max(1.0f, viewport->WorkSize.y - top - margin));
			const ImGuiCond layoutCondition = resetSettingsLayout ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
			if (resetSettingsLayout)
			{
				ImGui::SetNextWindowDockID(0);
				ImGui::SetNextWindowViewport(viewport->ID);
			}
			ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - width - margin, viewport->WorkPos.y + top), layoutCondition);
			ImGui::SetNextWindowSize(ImVec2(width, height), layoutCondition);
			resetSettingsLayout = false;
			ImGui::SetNextWindowSizeConstraints(ImVec2(340.0f * uiScale, 260.0f * uiScale), ImVec2(FLT_MAX, FLT_MAX));
			const ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse;
			if (ImGui::Begin("Scene inspector###SceneInspector", &showSettings, flags))
			{
				AtmosphereConstantBuffer& atmosphere = _atmosphereConstantBufferData;

				ImGui::TextDisabled("EARTH / METERS");
				ImGui::SameLine(ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight());
				ImGui::TextDisabled("(?)");
				ImGui::SetItemTooltip("Drag the title bar out to detach this panel.\nF1 hides or restores the interface.\nUse ... > Bring inspector back to reset its position.");

				if (ImGui::BeginTabBar("Renderer tabs"))
				{
					if (ImGui::BeginTabItem("Scene"))
					{
						if (ImGui::Button("Orbit", ImVec2((ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f, 0)))
						{
							const AtmosphereConstantBuffer& atmosphere = _atmosphereConstantBufferData;
							const float sunAngle = atmosphere._sunDegree * Math::kToRadian;
							const float earthAngle = sunAngle - 25.0f * Math::kToRadian;
							const float3 earthDirection(0, Math::sin(earthAngle), Math::cos(earthAngle));
							const float3 sunDirection(0, Math::sin(sunAngle), Math::cos(sunAngle));
							const float3 center(atmosphere._planetCentre[0], atmosphere._planetCentre[1], atmosphere._planetCentre[2]);
							Camera::gMainCamera->setView(center - earthDirection * (4.0f * atmosphere._atmosphereRadius), earthDirection + sunDirection);
						}

						ImGui::SameLine();
						if (ImGui::Button("Surface", ImVec2(-FLT_MIN, 0)))
							Camera::gMainCamera->setView(float3(atmosphere._planetCentre[0] + 3.0f, atmosphere._planetCentre[1] + atmosphere._densityReferenceRadius + 23.0f, atmosphere._planetCentre[2] - 50.0f), float3(0, 0, 1));

						ImGui::Text("Altitude: %.1f km", atmosphere._cameraAltitude / 1000.0f);

						if (ImGui::CollapsingHeader("Shape & scale", ImGuiTreeNodeFlags_DefaultOpen))
						{
							if (ImGui::Button("Reset Earth atmosphere"))
							{
								const AtmosphereConstantBuffer defaults;
                                atmosphere._densityReferenceRadius = defaults._densityReferenceRadius;
                                atmosphere._densityTransitionRadius = defaults._densityTransitionRadius;
                                DK::memcpy(atmosphere._planetCentre, defaults._planetCentre, sizeof(atmosphere._planetCentre));
                                atmosphere._atmosphereRadius = defaults._atmosphereRadius;
                                atmosphere._rayleighHeight = defaults._rayleighHeight;
                                atmosphere._mieHeight = defaults._mieHeight;
                                atmosphere._scatteringScale = defaults._scatteringScale;
                                atmosphere._rayleighScale = defaults._rayleighScale;
                                atmosphere._mieScale = defaults._mieScale;
                                atmosphere._mieAbsorptionScale = defaults._mieAbsorptionScale;
                                atmosphere._mieAnisotropy = defaults._mieAnisotropy;
                                for (AtmosphereAbsorptionLayer& layer : atmosphere._absorptionLayers)
									layer = AtmosphereAbsorptionLayer();
                                atmosphere._absorptionLayers[0] = makeEarthOzoneLayer(atmosphere._densityReferenceRadius);
							}
							ImGui::InputFloat3("Center (XYZ)", atmosphere._planetCentre, "%.3g");
							ImGui::Text("Density reference radius (m): %.1f km", atmosphere._densityReferenceRadius / 1000.0f);
							ImGui::InputFloat("Density transition radius (m)", &atmosphere._densityTransitionRadius, 100.0f, 1000.0f, "%.1f");
							ImGui::InputFloat("Atmosphere radius (m)", &atmosphere._atmosphereRadius, 100.0f, 1000.0f, "%.1f");
#if defined(_DK_DEBUG_)
                            atmosphere.validate();
#endif

							if (ImGui::Button("Fit atmosphere to density profile"))
							{
								// 12 스케일 높이에서는 지수 밀도가 기준 밀도의 약 6e-6까지 내려간다.
								float top = atmosphere._densityReferenceRadius + 12.0f * Math::max(atmosphere._rayleighHeight, atmosphere._mieHeight);
								for (const AtmosphereAbsorptionLayer& layer : atmosphere._absorptionLayers)
								{
									if (layer._strength > 0.0f)
										top = Math::max(top, layer._peakRadius + layer._upperWidth);
								}
								atmosphere._atmosphereRadius = top;
							}
						}

                        if (ImGui::CollapsingHeader("Local geometry region"))
                        {
                            ImGui::Checkbox("Enable demo geometry", &_localGeometryEnabled);
                            ImGui::InputFloat3("Region centre", &_localGeometryCentre.x);
                            ImGui::InputFloat("Region radius (m)", &_localGeometryRadius);
                            ImGui::TextWrapped("This controls the existing demo scene, independently of atmosphere density radii. Disable for a gas-only scene.");

                            _localGeometryRadius = Math::max(_localGeometryRadius, 1.0f);
                        }

						if (ImGui::CollapsingHeader("Ocean"))
						{
							SceneManager& sceneManager = DuckingEngine::getInstance().getSceneManagerWritable();
							SceneManager::Ocean& ocean = sceneManager.getOceanWritable();
							InspectorProperty("Height scale", [&] { ImGui::InputFloat("##value", &ocean._heightScale); });
						}

						ImGui::EndTabItem();
					}
					if (ImGui::BeginTabItem("Light"))
					{
						if (ImGui::CollapsingHeader("Sun", ImGuiTreeNodeFlags_DefaultOpen))
						{
							InspectorProperty("Sun angle (deg)", [&] { ImGui::DragFloat("##value", &_atmosphereConstantBufferData._sunDegree, 0.1f, 0.0f, 0.0f, "%.3f"); });
							InspectorProperty("Solar irradiance (relative)", [&] { ImGui::DragFloat("##value", &atmosphere._sunIrradiance, 0.1f, 0.0f, 100000.0f, "%.2f"); });
							InspectorProperty("Sun color (linear RGB)", [&] { ImGui::ColorEdit3("##value", atmosphere._sunColor, ImGuiColorEditFlags_Float); });
							ImGui::TextDisabled("Relative HDR units; color normalized to unit luminance.");
							InspectorProperty("Disk radius (deg)", [&] { ImGui::DragFloat("##value", &atmosphere._sunAngularRadius, 0.01f, 0.01f, 5.0f, "%.3f"); });
							InspectorProperty("Disk brightness", [&] { ImGui::DragFloat("##value", &atmosphere._sunRadianceScale, 0.01f, 0.0f, 100.0f, "%.2f"); });
#if defined(_DK_DEBUG_)
                            atmosphere.validate();
#endif
						}
						InspectorProperty("Foliage transmission", [&] { ImGui::Checkbox("##value", &_foliageTransmissionEnabled); });
						InspectorProperty("Canopy sky occlusion", [&] { ImGui::CheckboxFlags("##value", &_ambientOcclusionConstantBufferData._canopyOcclusionEnabled, 1u); });
						InspectorProperty("Canopy scattered light", [&] { ImGui::SliderFloat("##value", &_ambientOcclusionConstantBufferData._canopyScatteringStrength, 0.0f, 4.0f, "%.2f"); });
						InspectorProperty("Ambient occlusion radius (m)", [&] { ImGui::SliderFloat("##value", &_ambientOcclusionConstantBufferData._ambientOcclusionRadius, 0.1f, 4.0f, "%.1f"); });
						InspectorProperty("Ambient occlusion strength", [&] { ImGui::SliderFloat("##value", &_ambientOcclusionConstantBufferData._ambientOcclusionStrength, 0.0f, 1.0f, "%.2f"); });
						if (ImGui::CollapsingHeader("Scattering"))
						{
							InspectorProperty("Rayleigh height", [&] { ImGui::InputFloat("##value", &atmosphere._rayleighHeight, 0, 0, "%.6f"); });
							InspectorProperty("Mie height", [&] { ImGui::InputFloat("##value", &atmosphere._mieHeight, 0, 0, "%.6f"); });
                            InspectorProperty("Rayleigh amount", [&] { ImGui::DragFloat("##value", &atmosphere._rayleighScale, 0.01f, 0.0f, 10.0f); });
                            InspectorProperty("Mie scattering", [&] { ImGui::DragFloat("##value", &atmosphere._mieScale, 0.01f, 0.0f, 10.0f); });
                            InspectorProperty("Mie absorption", [&] { ImGui::DragFloat("##value", &atmosphere._mieAbsorptionScale, 0.01f, 0.0f, 10.0f); });
                            InspectorProperty("Mie anisotropy", [&] { ImGui::SliderFloat("##value", &atmosphere._mieAnisotropy, -0.95f, 0.95f); });
                            InspectorProperty("Multiple scattering", [&] { ImGui::SliderFloat("##value", &atmosphere._multipleScatteringStrength, 0.0f, 1.0f); });
                            InspectorProperty("Max scattering order", [&] {
                                int order = static_cast<int>(atmosphere._multipleScatteringMaxOrder);
                                if (ImGui::SliderInt("##value", &order, 1, 8))
                                    atmosphere._multipleScatteringMaxOrder = static_cast<uint32>(order);
                            });
                            InspectorProperty("Sky lighting", [&] { ImGui::SliderFloat("##value", &atmosphere._skyLightingStrength, 0.0f, 2.0f); });
							InspectorProperty("Density multiplier", [&] { ImGui::DragFloat("##value", &atmosphere._scatteringScale, 0.01f, 0.0f, 0.0f, "%.2f"); });
#if defined(_DK_DEBUG_)
                            atmosphere.validate();
#endif
						}
                        if (ImGui::CollapsingHeader("Volumetric clouds"))
                        {
                            InspectorProperty("Enabled", [&] {
                                bool enabled = _cloudConstantBufferData._cloudEnabled != 0u;
                                if (ImGui::Checkbox("##value", &enabled))
                                    _cloudConstantBufferData._cloudEnabled = enabled ? 1u : 0u;
                            });
                            InspectorProperty("Step jitter", [&] {
                                bool jitterEnabled = _cloudConstantBufferData._cloudStepJitterEnabled != 0u;
                                if (ImGui::Checkbox("##value", &jitterEnabled))
                                    _cloudConstantBufferData._cloudStepJitterEnabled = jitterEnabled ? 1u : 0u;
                            });
                            InspectorProperty("Temporal (half res)", [&] {
                                bool temporalEnabled = _cloudConstantBufferData._cloudTemporalEnabled != 0u;
                                if (ImGui::Checkbox("##value", &temporalEnabled))
                                {
                                    _cloudConstantBufferData._cloudTemporalEnabled = temporalEnabled ? 1u : 0u;
                                    _cloudConstantBufferData._cloudHistoryValid = 0u;
                                }
                            });
                            InspectorProperty("History weight", [&] { ImGui::SliderFloat("##value", &_cloudConstantBufferData._cloudHistoryWeight, 0.0f, 0.98f); });
                            InspectorProperty("Coverage", [&] { ImGui::SliderFloat("##value", &_cloudConstantBufferData._cloudCoverage, 0.0f, 1.0f); });
                            InspectorProperty("Wind XZ (m/s)", [&] { ImGui::DragFloat2("##value", _cloudConstantBufferData._cloudWindSpeedXZ, 0.1f, 0.0f, 0.0f, "%.1f"); });
                            const float3 cloudBase(atmosphere._planetCentre[0], atmosphere._planetCentre[1] + atmosphere._densityReferenceRadius + _cloudConstantBufferData._cloudBaseHeight, atmosphere._planetCentre[2]);
                            const float cloudThickness = _cloudConstantBufferData._cloudTopHeight - _cloudConstantBufferData._cloudBaseHeight;
                            if (ImGui::Button("Cloud layer"))
                                Camera::gMainCamera->setView(cloudBase + float3(0.0f, cloudThickness * 0.5f, 0.0f), float3(0.0f, 0.0f, 1.0f));
                            ImGui::SameLine();
                            if (ImGui::Button("Above clouds"))
                                Camera::gMainCamera->setView(cloudBase + float3(0.0f, cloudThickness * 1.5f, 0.0f), float3(0.0f, -0.5f, 1.0f));
                        }

                        if (ImGui::CollapsingHeader("Surface to atmosphere"))
                        {
                            InspectorProperty("Sun shadow strength", [&] { ImGui::SliderFloat("##value", &_shadowCascadeConstantBufferData._shadowStrength, 0.0f, 1.0f); });
                            InspectorProperty("Reflected light strength", [&] { ImGui::SliderFloat("##value", &atmosphere._surfaceBounceStrength, 0.0f, 2.0f); });
                            InspectorProperty("Max cascade half-width (m)", [&] { ImGui::InputFloat("##value", &_shadowCascadeMaxExtent); });
                            InspectorProperty("Cascade depth (m)", [&] { ImGui::InputFloat("##value", &_shadowCascadeDepth); });
                            InspectorProperty("Shadow normal bias (texels)", [&] { ImGui::InputFloat("##value", &_shadowCascadeConstantBufferData._shadowBiasTexelCount); });
                            InspectorProperty("Bounce samples", [&] { ImGui::SliderInt("##value", reinterpret_cast<int*>(&atmosphere._surfaceBounceSamples), 8, static_cast<int>(SURFACE_BOUNCE_MAX_SAMPLES)); });
#if defined(_DK_DEBUG_)
                            validateShadowCascadeParameters();
                            atmosphere.validate();
#endif
                            ImGui::TextWrapped("Four 2048x2048 shadow cascades (1/64, 1/16, 1/4, full half-width), with blended boundaries. The outer capture feeds the 16x16x16 bounce field.");
                        }
                        if (ImGui::CollapsingHeader("Gas absorption layers"))
                        {
                            ImGui::TextWrapped("Independent RGB absorption shells. Radii are measured from the planet centre; zero amount disables a layer.");
                            if (ImGui::Button("Earth ozone example (layer 0)"))
                                atmosphere._absorptionLayers[0] = makeEarthOzoneLayer(atmosphere._densityReferenceRadius);
                            for (uint32 i = 0; i < DK_COUNT_OF(atmosphere._absorptionLayers); ++i)
                            {
                                ImGui::PushID(static_cast<int>(i));
                                ImGui::Text("Layer %u", i);
                                AtmosphereAbsorptionLayer& layer = atmosphere._absorptionLayers[i];
                                InspectorProperty("Amount", [&] { ImGui::DragFloat("##value", &layer._strength, 0.01f, 0.0f, 10.0f); });
                                float inverseKm[3] = { layer._extinction[0] * 1000, layer._extinction[1] * 1000, layer._extinction[2] * 1000 };
                                InspectorProperty("Absorption RGB (1/km)", [&] { ImGui::InputFloat3("##value", inverseKm, "%.6f"); });
                                InspectorProperty("Peak radius (m)", [&] { ImGui::InputFloat("##value", &layer._peakRadius, 100, 1000, "%.1f"); });
                                InspectorProperty("Lower width (m)", [&] { ImGui::InputFloat("##value", &layer._lowerWidth); });
                                InspectorProperty("Upper width (m)", [&] { ImGui::InputFloat("##value", &layer._upperWidth); });
								for (uint32 c = 0; c < 3u; ++c)
									layer._extinction[c] = inverseKm[c] / 1000.0f;
#if defined(_DK_DEBUG_)
                                layer.validate(i);
#endif
                                ImGui::PopID();
                            }
                        }
						if (ImGui::CollapsingHeader("Sampling quality"))
						{
							InspectorProperty("Atmosphere quality", [&] {
								const char* const qualities[] = { "Production", "Low" };
								int qualityIndex = static_cast<int>(_atmosphereQuality);
								if (ImGui::Combo("##value", &qualityIndex, qualities, DK_COUNT_OF(qualities)))
									_atmosphereQuality = static_cast<AtmosphereQuality>(qualityIndex);
							});
							if (_atmosphereQuality == AtmosphereQuality::Production)
							{
								InspectorProperty("View work budget", [&] { ImGui::SliderInt("##value", reinterpret_cast<int*>(&atmosphere._viewNodeBudget), 128, 256); });
								InspectorProperty("Initial view intervals", [&] { ImGui::DragInt("##value", reinterpret_cast<int*>(&atmosphere._numInScatteringPoints), 1.0f, 1, 128); });
							}
                            InspectorProperty("Transmittance LUT work budget", [&] { ImGui::SliderInt("##value", reinterpret_cast<int*>(&atmosphere._opticalNodeBudget), 64, 128); });
                            InspectorProperty("Relative error", [&] { ImGui::DragFloat("##value", &atmosphere._integrationRelativeTolerance, 0.0001f, 0.00001f, 0.05f, "%.5f"); });
							InspectorProperty("Subdivision depth", [&] { ImGui::DragInt("##value", reinterpret_cast<int*>(&atmosphere._integrationMaxDepth), 1.0f, 0, 10); });
							InspectorProperty("Initial transmittance LUT intervals", [&] { ImGui::DragInt("##value", reinterpret_cast<int*>(&_atmosphereConstantBufferData._opticalDepthPointCount), 1.0f, 1, 64); });
						}
						ImGui::EndTabItem();
					}
					if (ImGui::BeginTabItem("Image"))
					{
						ImGui::SeparatorText("Tone mapping");
						InspectorProperty("Exposure compensation (EV)", [&] { ImGui::DragFloat("##value", &atmosphere._exposureEV, 0.1f, -16.0f, 16.0f, "%.1f"); });
						ImGui::SeparatorText("Ground fog");
						InspectorProperty("Extinction at base (1/m)", [&] { ImGui::DragFloat("##value", &atmosphere._fogExtinction, 0.0001f, 0.0f, 0.1f, "%.4f"); });
						InspectorProperty("Base height (m)", [&] { ImGui::DragFloat("##value", &atmosphere._fogBaseWorldHeight, 1.0f, 0.0f, 0.0f, "%.0f"); });
						InspectorProperty("Falloff height (m)", [&] { ImGui::DragFloat("##value", &atmosphere._fogFalloffHeight, 1.0f, 1.0f, 2000.0f, "%.0f"); });
						InspectorProperty("Scattering anisotropy", [&] { ImGui::SliderFloat("##value", &atmosphere._fogAnisotropy, 0.0f, 0.95f, "%.2f"); });
						ImGui::SeparatorText("Bloom");
						InspectorProperty("Intensity", [&] { ImGui::SliderFloat("##value", &atmosphere._bloomStrength, 0.0f, 1.0f, "%.2f"); });
						InspectorProperty("Radius (px)", [&] { ImGui::DragFloat("##value", &atmosphere._bloomRadius, 1.0f, 1.0f, 32.0f, "%.0f"); });
						InspectorProperty("Threshold", [&] { ImGui::DragFloat("##value", &atmosphere._bloomThreshold, 0.05f, 0.0f, 0.0f, "%.2f"); });
						ImGui::EndTabItem();
					}
					if (ImGui::BeginTabItem("Debug"))
					{
#if defined(_DK_DEBUG_)
						if (ImGui::Button("Reload shaders"))
							gIsReload = true;
						if (shaderReloadStatus != nullptr)
							ImGui::TextUnformatted(shaderReloadStatus);
#endif
						const float3& position = Camera::gMainCamera->get_worldTransform().get_translation();
						float3 rotation;
						Camera::gMainCamera->get_worldTransform().get_rotation().toEuler(rotation);
						ImGui::TextWrapped("Position: %.2f, %.2f, %.2f", position.x, position.y, position.z);
						ImGui::TextWrapped("Rotation (rad): %.2f, %.2f, %.2f", rotation.x, rotation.y, rotation.z);
						ImGui::Spacing();
						if (ImGui::CollapsingHeader("Experimental ray tracing"))
						{
							RaytracingRenderer& rtRenderer = DuckingEngine::getInstance().GetRaytracingRendererWritable();
							ImGui::Text("Accumulated samples: %u", rtRenderer._sampleCount);
							const char* kSamplingModeStr[] =
							{
								"Uniform",
								"Cosine",
							};
							const char* kRaytracingMode[] =
							{
								"Brute force",
								"Next event estimation",
							};
							if (EnumCombo("Sampling", rtRenderer._samplingMode, kSamplingModeStr, static_cast<uint32>(RaytracingRenderer::SamplingMode::COUNT)))
							{
								rtRenderer.resetAccumulation();
							}
							if (EnumCombo("Integrator", rtRenderer._mode, kRaytracingMode, static_cast<uint32>(RaytracingRenderer::Mode::COUNT)))
							{
								rtRenderer.resetAccumulation();
							}
						}
						ImGui::Checkbox("Stats overlay", &_statsOverlayEnabled);
						ImGui::TextDisabled("F1: show / hide all UI");
						ImGui::EndTabItem();
					}
#if defined(_DK_DEBUG_)
					if (ImGui::BeginTabItem("GPU"))
					{
						ImGui::Text("Static placements: %u draws, %u mesh instances", _staticMeshDrawCount, _staticMeshInstanceCount);
						ImGui::Text("Visible chunks: %u / %u, triangles: %llu", _staticMeshVisibleChunkCount, _staticMeshTotalChunkCount, _staticMeshTriangleCount);
						if (ImGui::Button("Reset peaks"))
							renderModule.resetGpuTimingPeaks();
						if (ImGui::BeginTable("GPU timings", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY))
						{
							ImGui::TableSetupColumn("Scope");
							ImGui::TableSetupColumn("GPU (ms)");
							ImGui::TableSetupColumn("Peak (ms)");
							ImGui::TableSetupScrollFreeze(0, 1);
							ImGui::TableHeadersRow();
							const DKVector<RenderModule::GpuTiming>& timings = renderModule.getGpuTimings();
							const auto drawTiming = [&](const auto& drawChildTiming, uint32 timingIndex) -> void
							{
								const RenderModule::GpuTiming& timing = timings[timingIndex];
								const bool hasChildren = timing._childIndices.empty() == false;
								ImGui::TableNextRow();
								ImGui::TableSetColumnIndex(0);
								ImGui::PushID(static_cast<int>(timingIndex));
								const ImGuiTreeNodeFlags flags = hasChildren ? ImGuiTreeNodeFlags_SpanAvailWidth : ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
								const bool expanded = ImGui::TreeNodeEx(timing._name.c_str(), flags);
								ImGui::SetItemTooltip("Depth: %u\nGPU time includes child scopes", timing._depth);
								ImGui::TableSetColumnIndex(1);
								if (timing._executionCount > 0)
								{
									ImGui::Text("%.3f", timing._milliseconds);
									ImGui::SetItemTooltip("Scope executions: %u", timing._executionCount);
								}
								else
								{
									ImGui::TextDisabled(renderModule.hasGpuTimings() ? "Skipped" : "Pending");
								}
								ImGui::TableSetColumnIndex(2);
								ImGui::Text("%.3f", timing._peakMilliseconds);
								if (hasChildren && expanded)
								{
									for (uint32 childIndex : timing._childIndices)
										drawChildTiming(drawChildTiming, childIndex);
									ImGui::TreePop();
								}
								ImGui::PopID();
							};
							for (uint32 timingIndex = 0; timingIndex < timings.size(); ++timingIndex)
							{
								if (timings[timingIndex]._depth == 0)
									drawTiming(drawTiming, timingIndex);
							}
							ImGui::TableNextRow();
							ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ImGui::GetColorU32(ImGuiCol_TableHeaderBg));
							ImGui::TableSetColumnIndex(0);
							ImGui::TextUnformatted("Total");
							ImGui::SetItemTooltip("Sum of top-level scope times for the frame");
							ImGui::TableSetColumnIndex(1);
							if (renderModule.hasGpuTimings())
								ImGui::Text("%.3f", renderModule.getGpuTotalMilliseconds());
							else
								ImGui::TextDisabled("Pending");
							ImGui::TableSetColumnIndex(2);
							ImGui::Text("%.3f", renderModule.getGpuTotalPeakMilliseconds());
							ImGui::EndTable();
						}
						ImGui::EndTabItem();
					}
#endif
					ImGui::EndTabBar();
				}
#if defined(_DK_DEBUG_)
                atmosphere.validate();
#endif
				atmosphere._multipleScatteringMaxOrder = Math::clamp(atmosphere._multipleScatteringMaxOrder, 1u, 8u);
				atmosphere._sunAngularRadius = Math::clamp(atmosphere._sunAngularRadius, 0.01f, 5.0f);
				atmosphere._sunRadianceScale = Math::clamp(atmosphere._sunRadianceScale, 0.0f, 100.0f);
				atmosphere._exposureEV = Math::clamp(atmosphere._exposureEV, -16.0f, 16.0f);
				atmosphere._bloomStrength = Math::clamp(atmosphere._bloomStrength, 0.0f, 1.0f);
				atmosphere._bloomRadius = Math::clamp(atmosphere._bloomRadius, 1.0f, 32.0f);
				atmosphere._bloomThreshold = Math::max(atmosphere._bloomThreshold, 0.0f);
			}
			ImGui::End();
		}

		ImGui::Render();
	}
#endif

#if defined(_DK_DEBUG_)
    void SceneRenderer::validateShadowCascadeParameters() const
    {
        DK_ASSERT_LOG(std::isfinite(_shadowCascadeMaxExtent) && _shadowCascadeMaxExtent > 0.0f, "Invalid _shadowCascadeMaxExtent=%g", _shadowCascadeMaxExtent);
        DK_ASSERT_LOG(std::isfinite(_shadowCascadeDepth) && _shadowCascadeDepth > 0.0f, "Invalid _shadowCascadeDepth=%g", _shadowCascadeDepth);
        DK_ASSERT_LOG(2.0f * _shadowCascadeMaxExtent / SURFACE_BOUNCE_GRID >= SURFACE_BOUNCE_MIN_CELL_WORLD_SIZE, "Surface bounce cell is too small: _shadowCascadeMaxExtent=%g, grid=%u, minimum cell size=%g", _shadowCascadeMaxExtent, SURFACE_BOUNCE_GRID, SURFACE_BOUNCE_MIN_CELL_WORLD_SIZE);
        const ShadowCascadeConstantBuffer& shadowCascades = _shadowCascadeConstantBufferData;
        DK_ASSERT_LOG(std::isfinite(shadowCascades._shadowBiasTexelCount) && shadowCascades._shadowBiasTexelCount >= 0.0f, "Invalid _shadowBiasTexelCount=%g", shadowCascades._shadowBiasTexelCount);
    }
#endif

    void SceneRenderer::prepareShadowCascades(const float3& cameraPosition, const float3& directionalLightDir, bool shadowCascadesEnabled)
    {
		ShadowCascadeConstantBuffer& shadowCascades = _shadowCascadeConstantBufferData;

#if defined(_DK_DEBUG_)
        validateShadowCascadeParameters();
#endif
        shadowCascades._shadowCascadesEnabled = shadowCascadesEnabled ? 1u : 0u;

        const float depth = _shadowCascadeDepth;
        const float3 hint = Math::abs(directionalLightDir.y) < 0.99f ? float3::Up : float3::Right;

		float3 r3 = hint.cross(directionalLightDir);
		r3.normalize();
		float3 u3 = directionalLightDir.cross(r3);
		u3.normalize();

        const float3 right(r3.x, r3.y, r3.z), up(u3.x, u3.y, u3.z);

        double (*const doublePrecisionDot)(const float3&, const float3&) = [](const float3& a, const float3& b)
        {
            return double(a.x) * b.x + double(a.y) * b.y + double(a.z) * b.z;
        };
        for (uint32 cascadeIndex = 0; cascadeIndex < DK_SHADOW_CASCADE_COUNT; ++cascadeIndex)
        {
            const float extent = _shadowCascadeMaxExtent / float(1u << (2u * (DK_LAST_SHADOW_CASCADE_INDEX - cascadeIndex)));
            const RenderPassTargets& map = _shadowCascadePasses[cascadeIndex]->_binding._target->_targets;
            const float cell = 2.0f * extent / DK_SHADOW_CASCADE_MAP_SIZE;
            const float snapRight = std::round(doublePrecisionDot(cameraPosition, right) / cell) * cell - doublePrecisionDot(cameraPosition, right);
            const float snapUp = std::round(doublePrecisionDot(cameraPosition, up) / cell) * cell - doublePrecisionDot(cameraPosition, up);
            const float snapForward = std::round(doublePrecisionDot(cameraPosition, directionalLightDir) / (depth / 16.0)) * (depth / 16.0) - doublePrecisionDot(cameraPosition, directionalLightDir);

			// 캐스케이드 캡처 박스에서 태양에 가까운 면의 중앙위치
            const float3 eye(float(double(cameraPosition.x) + right.x * snapRight + up.x * snapUp + directionalLightDir.x * (snapForward - depth * 0.5)),
                             float(double(cameraPosition.y) + right.y * snapRight + up.y * snapUp + directionalLightDir.y * (snapForward - depth * 0.5)),
                             float(double(cameraPosition.z) + right.z * snapRight + up.z * snapUp + directionalLightDir.z * (snapForward - depth * 0.5)));
            const float3 origin = eye - cameraPosition;

			// cascade constant buffer에 덮어 씌울 것이기 때문에 복사한다음 cascade로 upload 수행
            SceneConstantBuffer scene = _sceneConstantBufferData;
            scene._resolution[0] = DK_SHADOW_CASCADE_MAP_SIZE;
            scene._resolution[1] = DK_SHADOW_CASCADE_MAP_SIZE;
            scene._cameraWorldMatrixInv = float4x4(
				right.x, up.x, directionalLightDir.x, 0,
				right.y, up.y, directionalLightDir.y, 0,
				right.z, up.z, directionalLightDir.z, 0,
				float(-doublePrecisionDot(eye, right)), float(-doublePrecisionDot(eye, up)), float(-doublePrecisionDot(eye, directionalLightDir)), 1
			);
            scene._cameraWorldMatrix = float4x4(right.x, right.y, right.z, 0, up.x, up.y, up.z, 0, directionalLightDir.x, directionalLightDir.y, directionalLightDir.z, 0, eye.x, eye.y, eye.z, 1);
            // Orthographic reversed Z: capture near -> 1, far -> 0.
            scene._cameraProjectionMatrix = float4x4(1 / extent, 0, 0, 0, 0, 1 / extent, 0, 0, 0, 0, -1 / depth, 0, 0, 0, 1, 1);

			_shadowCascadeSceneConstantsData[cascadeIndex] = scene;
			_shadowCascadeSceneConstantBuffers[cascadeIndex]->upload(&scene);

            // 깊이 전용 캐스케이드는 표면 정보 텍스처가 없어 무효 인덱스를 넣는다.
            const bool hasSurfaceData = map._colorCount != 0;
            shadowCascades._shadowCascades[cascadeIndex] = {
                { right.x, right.y, right.z, extent },
                { up.x, up.y, up.z, extent },
                { directionalLightDir.x, directionalLightDir.y, directionalLightDir.z, depth },
                { origin.x, origin.y, origin.z, 0.0f },
                hasSurfaceData ? map._colors[0]._texture->getSRV() : UINT32_MAX,
                hasSurfaceData ? map._colors[1]._texture->getSRV() : UINT32_MAX,
                hasSurfaceData ? map._colors[2]._texture->getSRV() : UINT32_MAX,
                map._depth._texture->getSRV()
            };
        }
        _shadowCascadeConstantBuffer->upload(&shadowCascades);
    }

    void SceneRenderer::renderShadowCascades(RenderModule& renderModule)
    {
        const uint32 firstCascadeIndex = _shadowCascadeConstantBufferData._shadowStrength <= 0.0f ? DK_LAST_SHADOW_CASCADE_INDEX : 0u;
		for (uint32 cascadeIndex = firstCascadeIndex; cascadeIndex < DK_SHADOW_CASCADE_COUNT; ++cascadeIndex)
		{
			startRenderPass(renderModule, *_shadowCascadePasses[cascadeIndex]);
			drawSceneGeometry(renderModule, _shadowCascadeSceneConstantBuffers[cascadeIndex], _shadowCascadeSceneConstantsData[cascadeIndex], false);
			endRenderPass();
		}
    }

    void SceneRenderer::updateSurfaceTransport()
    {
        const ShadowCascadeConstantBuffer& shadowCascades = _shadowCascadeConstantBufferData;
        if (shadowCascades._shadowCascadesEnabled == 0u)
        {
            _surfaceTransportValid = false;
            return;
        }

        const AtmosphereConstantBuffer& atmosphere = _atmosphereConstantBufferData;
        const uint64 now = GetTickCount64();
        const bool changed = _surfaceTransportValid == false || memcmp(&atmosphere, &_cachedSurfaceParameters, sizeof(atmosphere)) != 0
            || memcmp(&shadowCascades, &_cachedShadowCascadeParameters, sizeof(shadowCascades)) != 0;
        const bool updateBounce = changed || now - _lastSurfaceTransportUpdate >= 100u;
        if (updateBounce == false && shadowCascades._shadowStrength <= 0.0f)
			return;

        RenderModule& renderModule = DuckingEngine::getInstance().GetRenderModuleWritable();
        renderShadowCascades(renderModule);

        if (updateBounce && atmosphere._surfaceBounceStrength > 0.0f)
        {
            startRenderPass(renderModule, *_surfaceBouncePass);
			{
				startPipeline("AtmosphereSurfaceBouncePipeline");
				{
					renderModule.resourceBarrierTransition(_surfaceBounce, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
				setConstantBuffer("SceneConstantBuffer", _sceneConstantBuffer);
					setConstantBuffer("AtmosphereConstantBuffer", _atmosphereConstantBuffer);
					setConstantBuffer("ShadowCascadeConstantBuffer", _shadowCascadeConstantBuffer);
				setConstantBuffer("CloudConstantBuffer", _cloudConstantBuffer);
					setRootConstantParameter("_surfaceBounceOutputUav", _surfaceBounce->getUAV());
					renderModule.dispatch(SURFACE_BOUNCE_GRID * SURFACE_BOUNCE_GRID, SURFACE_BOUNCE_GRID, 1u);
					renderModule.resourceBarrierTransition(_surfaceBounce, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
				}
				endPipeline();
			}
			endRenderPass();
        }

		if (updateBounce == false)
			return;

        _cachedSurfaceParameters = atmosphere;
        _cachedShadowCascadeParameters = shadowCascades;
        _lastSurfaceTransportUpdate = now;
        _surfaceTransportValid = true;
        _skyLightingValid = false; // Only invalidate when capture/bounce data were refreshed.
    }
    void SceneRenderer::drawSceneGeometry(RenderModule& renderModule, const IBufferRef& sceneConstants, const SceneConstantBuffer& sceneConstantsData, bool includeDebug)
    {
        RenderModule& currentRenderModule = renderModule;
		if (_renderLocalScene)
		{
			// 깊이 전용 패스는 픽셀 셰이더가 없는 파이프라인에 머티리얼 상수 버퍼를 묶지 않는다.
			const bool writesColor = gCurrentBindedRenderPass->_binding._target->_definition._colorCount != 0;
#if 0
			startPipeline("SkyDomePipeline");
			{
				setConstantBuffer("SceneConstantBuffer", sceneConstants->GetGPUVirtualAddress());

				SceneManager& sceneManager = DuckingEngine::getInstance().getSceneManagerWritable();
				SceneManager::SkyDome& skyDome = sceneManager.getSkyDomeWritable();

				renderModule.setVertexBuffers(0, 1, skyDome._mesh._vertexBufferView.get());
				renderModule.setIndexBuffer(skyDome._mesh._indexBufferView.get());
				renderModule.drawIndexedInstanced(static_cast<UINT>(skyDome._mesh._indexCount), 1, 0, 0, 0);
			}
			endPipeline();
#endif

#if 1
			startPipeline("TerrainClipmapPipeline");
			{
				setConstantBuffer("SceneConstantBuffer", sceneConstants);

				SceneManager& sceneManager = DuckingEngine::getInstance().getSceneManagerWritable();
				SceneManager::Terrain& terrain = sceneManager.getTerrainWritable();
				Material* material = terrain._material.get();
				if (writesColor)
					setConstantBuffer(material->get_materialNameHash(), material->get_parameterBufferForGPUWritable());
				setConstantBuffer("TerrainStreamingConstants", terrain._streamingBuffer);

				const ShaderParameter* meshParameter = gCurrentBindedPipeline->getShaderParameter("TerrainMeshConstantBuffer");
				RENDERING_VERIFY(meshParameter, "TerrainMeshConstantBuffer");
				uint32 terrainBufferIndex = 0;
				const auto drawTerrainMesh = [&](const SceneManager::Mesh& mesh)
				{
					DK_ASSERT_LOG(terrainBufferIndex < terrain._terrainConstantBuffer.size(), "Terrain draw is missing mesh constants");
					renderModule.bindConstantBuffer(meshParameter->_rootParameterIndex, terrain._terrainConstantBuffer[terrainBufferIndex++], gCurrentBindedPipeline->_type);
					renderModule.setVertexBuffers(0, 1, mesh._vertexBufferView.get());
					renderModule.setIndexBuffer(mesh._indexBufferView.get());
					renderModule.drawIndexedInstanced(mesh._indexCount, 1, 0, 0, 0);
				};
				if (terrain.hasGrid())
					drawTerrainMesh(terrain._grid);
				else
				{
					drawTerrainMesh(terrain._cross);
					for (uint32 level = 0; level < SceneManager::Terrain::NUM_CLIPMAP_LEVELS; ++level)
					{
						for (uint32 x = 0; x < 4; ++x)
						{
							for (uint32 z = 0; z < 4; ++z)
							{
								if (level != 0 && (x == 1 || x == 2) && (z == 1 || z == 2))
									continue;
								drawTerrainMesh(terrain._patch);
							}
						}
						drawTerrainMesh(terrain._filter);
						if (level + 1 < SceneManager::Terrain::NUM_CLIPMAP_LEVELS)
						{
							drawTerrainMesh(terrain._seam);
							drawTerrainMesh(terrain._trim);
						}
					}
				}
			}
			endPipeline();
#endif

			startPipeline("StaticMeshInstancedPipeline");
			{
				setConstantBuffer("SceneConstantBuffer", sceneConstants);
				const float4x4 viewProjection = sceneConstantsData._cameraWorldMatrixInv * sceneConstantsData._cameraProjectionMatrix;
				const DKArray<float4, 6> frustumPlanes = {
					float4(viewProjection._14 + viewProjection._11, viewProjection._24 + viewProjection._21, viewProjection._34 + viewProjection._31, viewProjection._44 + viewProjection._41),
					float4(viewProjection._14 - viewProjection._11, viewProjection._24 - viewProjection._21, viewProjection._34 - viewProjection._31, viewProjection._44 - viewProjection._41),
					float4(viewProjection._14 + viewProjection._12, viewProjection._24 + viewProjection._22, viewProjection._34 + viewProjection._32, viewProjection._44 + viewProjection._42),
					float4(viewProjection._14 - viewProjection._12, viewProjection._24 - viewProjection._22, viewProjection._34 - viewProjection._32, viewProjection._44 - viewProjection._42),
					float4(viewProjection._13, viewProjection._23, viewProjection._33, viewProjection._43),
					float4(viewProjection._14 - viewProjection._13, viewProjection._24 - viewProjection._23, viewProjection._34 - viewProjection._33, viewProjection._44 - viewProjection._43)
				};
				if (includeDebug)
				{
					_staticMeshDrawCount = 0;
					_staticMeshInstanceCount = 0;
					_staticMeshVisibleChunkCount = 0;
					_staticMeshTotalChunkCount = 0;
					_staticMeshTriangleCount = 0;
				}
				struct InstanceDrawRange
				{
					uint32 _firstInstance;
					uint32 _instanceCount;
				};
				// 섀도 패스도 주 카메라 거리로 상세도를 골라야 화면의 나무와 그림자 모양이 일치한다.
				const float3 lodViewPosition = Camera::gMainCamera->get_worldTransform().get_translation();
				setRootConstantParameter("_lodViewPositionX", lodViewPosition.x);
				setRootConstantParameter("_lodViewPositionY", lodViewPosition.y);
				setRootConstantParameter("_lodViewPositionZ", lodViewPosition.z);
				const TerrainStreamingConstants& terrainStreaming = DuckingEngine::getInstance().getSceneManagerWritable().getTerrainWritable()._streamingConstants;
				DKVector<InstanceDrawRange> visibleRanges;
				for (const StaticMeshInstanceBatch& batch : DuckingEngine::getInstance().GetSceneObjectManager().getStaticMeshInstanceBatches())
				{
					visibleRanges.clear();
					for (const StaticMeshInstanceChunk& chunk : batch._chunks)
					{
						if (includeDebug)
							++_staticMeshTotalChunkCount;
						// 지형이 올라오지 않은 곳의 나무는 허공에 떠 보이므로 그리지 않는다. 전체 맵 프록시가 생기면 필요 없다.
						if (intersectsViewDistanceRange(chunk, lodViewPosition, batch._minimumViewDistance, batch._maximumViewDistance) == false || intersectsGeometryFrustum(chunk, frustumPlanes) == false || isTerrainResident(chunk, terrainStreaming) == false)
							continue;
						if (visibleRanges.empty() == false && visibleRanges.back()._firstInstance + visibleRanges.back()._instanceCount == chunk._firstInstance)
							visibleRanges.back()._instanceCount += chunk._instanceCount;
						else
							visibleRanges.push_back({ chunk._firstInstance, chunk._instanceCount });
						if (includeDebug)
						{
							++_staticMeshVisibleChunkCount;
							_staticMeshInstanceCount += chunk._instanceCount;
						}
					}
					if (visibleRanges.empty())
						continue;

					setShaderResourceView("_staticMeshInstances", batch._staticMeshInstances);
					setRootConstantParameter("_minimumViewDistance", batch._minimumViewDistance);
					setRootConstantParameter("_maximumViewDistance", batch._maximumViewDistance);
					setRootConstantParameter("_windBendMeters", batch._windBendMeters);
					for (const StaticMeshModel::SubMeshType& subMesh : batch._model->get_subMeshArr())
					{
						const Material* material = subMesh._material.get();
						setConstantBuffer(material->get_materialNameHash(), material->get_parameterBufferForGPU());
						renderModule.setVertexBuffers(0, 1, subMesh._vertexBufferView.get());
						renderModule.setIndexBuffer(subMesh._indexBufferView.get());
						for (const InstanceDrawRange& range : visibleRanges)
						{
							setRootConstantParameter("_firstInstance", range._firstInstance);
							renderModule.drawIndexedInstanced(static_cast<uint32>(subMesh._indices.size()), range._instanceCount, 0, 0, 0);
							if (includeDebug)
							{
								++_staticMeshDrawCount;
								_staticMeshTriangleCount += uint64(subMesh._indices.size() / 3) * range._instanceCount;
							}
						}
					}
				}
			}
			endPipeline();

			startPipeline("StaticMeshStandardPipeline");
			{
				setConstantBuffer("SceneConstantBuffer", sceneConstants);

				for (const SceneObject& sceneObject : DuckingEngine::getInstance().GetSceneObjectManager().getSceneObjects())
				{
					if (sceneObject._sceneObjectConstantBuffer == nullptr)
						continue;

					setConstantBuffer("SceneObjectConstantBuffer", sceneObject._sceneObjectConstantBuffer);

					uint32 componentCount = static_cast<uint32>(sceneObject.getComponents().size());
					for (uint32 componentIndex = 0; componentIndex < componentCount; ++componentIndex)
					{
						// #todo- component 완전 개편 필요해보임.
						// for문이 아니라 unity, unreal에서는 GetComponent<T>가 어떻게 작동하는지 보고 개편할 것
						// 참고링크: https://stackoverflow.com/questions/44105058/implementing-component-system-from-unity-in-c
						const StaticMeshComponent* staticMeshComponent = dynamic_cast<const StaticMeshComponent*>(sceneObject.getComponents()[componentIndex].get());
						if (staticMeshComponent == nullptr || staticMeshComponent->get_model() == nullptr)
							continue;

						const DKVector<StaticMeshModel::SubMeshType>& subMeshes = staticMeshComponent->get_model()->get_subMeshArr();
						for (uint32 subMeshIndex = 0; subMeshIndex < subMeshes.size(); ++subMeshIndex)
						{
							const StaticMeshModel::SubMeshType& subMesh = subMeshes[subMeshIndex];

							const Material* material = subMesh._material.get();
							setConstantBuffer(material->get_materialNameHash(), material->get_parameterBufferForGPU());

							renderModule.setVertexBuffers(0, 1, subMesh._vertexBufferView.get());
							renderModule.setIndexBuffer(subMesh._indexBufferView.get());
							renderModule.drawIndexedInstanced(static_cast<UINT>(subMesh._indices.size()), 1, 0, 0, 0);
						}
					}
				}
			}
			endPipeline();

			startPipeline("SkinnedMeshStandardPipeline");
			{
				setConstantBuffer("SceneConstantBuffer", sceneConstants);

				for (const SceneObject& sceneObject : DuckingEngine::getInstance().GetSceneObjectManager().getCharacterSceneObjects())
				{
					if (sceneObject._sceneObjectConstantBuffer == nullptr)
						continue;

					setConstantBuffer("SceneObjectConstantBuffer", sceneObject._sceneObjectConstantBuffer);

					uint32 componentCount = static_cast<uint32>(sceneObject.getComponents().size());
					for (uint32 componentIndex = 0; componentIndex < componentCount; ++componentIndex)
					{
						// #todo- component 완전 개편 필요해보임.
						// for문이 아니라 unity, unreal에서는 GetComponent<T>가 어떻게 작동하는지 보고 개편할 것
						// 참고링크: https://stackoverflow.com/questions/44105058/implementing-component-system-from-unity-in-c
						const SkinnedMeshComponent* skinnedMeshComponent = static_cast<const SkinnedMeshComponent*>(sceneObject.getComponents()[componentIndex].get());
						if (skinnedMeshComponent == nullptr || skinnedMeshComponent->_model == nullptr)
							continue;

						setConstantBuffer("SkeletonConstantBuffer", skinnedMeshComponent->_currentAnimationBufferCS);

						const DKVector<SkinnedMeshModel::SubMeshType>& subMeshes = skinnedMeshComponent->_model->get_subMeshArr();
						for (uint32 subMeshIndex = 0; subMeshIndex < subMeshes.size(); ++subMeshIndex)
						{
							const SkinnedMeshModel::SubMeshType& subMesh = subMeshes[subMeshIndex];

							const Material* material = subMesh._material.get();
							if (writesColor)
								setConstantBuffer(material->get_materialNameHash(), material->get_parameterBufferForGPU());

							renderModule.setVertexBuffers(0, 1, subMesh._vertexBufferView.get());
							renderModule.setIndexBuffer(subMesh._indexBufferView.get());
							renderModule.drawIndexedInstanced(static_cast<UINT>(subMesh._indices.size()), 1, 0, 0, 0);
						}
					}
				}
			}
			endPipeline();

#ifdef _DK_DEBUG_
            if (includeDebug)
            {
			EditorDebugDrawManager& debugDrawManager = EditorDebugDrawManager::getSingleton();
			const DKVector<SpherePrimitiveInfo>& spherePrimitiveInfo = debugDrawManager.get_primitiveInfoSphereArr();
			const uint32 sphereInstanceCount = static_cast<uint32>(spherePrimitiveInfo.size());
			if (sphereInstanceCount)
			{
				startPipeline("SpherePipeline");
				{
					setConstantBuffer("SceneConstantBuffer", sceneConstants);
					setShaderResourceView("SpherePrimitiveInfoBuffer", debugDrawManager.get_primitiveInfoSphereBuffer());
					renderModule.setVertexBuffers(0, 1, SpherePrimitiveInfo::kVertexBufferView.get());
					renderModule.setIndexBuffer(SpherePrimitiveInfo::kIndexBufferView.get());
					renderModule.drawIndexedInstanced(static_cast<UINT>(SpherePrimitiveInfo::indexCount), sphereInstanceCount, 0, 0, 0);
				}
				endPipeline();
			}
			const DKVector<LinePrimitiveInfo>& linePrimitiveInfo = debugDrawManager.get_primitiveInfoLineArr();
			const uint32 lineInstanceCount = static_cast<uint32>(linePrimitiveInfo.size());
			if (lineInstanceCount)
			{
				startPipeline("LinePipeline");
				{
					setConstantBuffer("SceneConstantBuffer", sceneConstants);
					setShaderResourceView("LinePrimitiveInfoBuffer", debugDrawManager.get_primitiveInfoLineBuffer());
					renderModule.setVertexBuffers(0, 1, LinePrimitiveInfo::kVertexBufferView.get());
					renderModule.setIndexBuffer(LinePrimitiveInfo::kIndexBufferView.get());
					renderModule.drawIndexedInstanced(static_cast<UINT>(LinePrimitiveInfo::indexCount), lineInstanceCount, 0, 0, 0);
				}
				endPipeline();
			}
			debugDrawManager.endUpdateRender();
            }
#endif
		}
    }

    void SceneRenderer::drawGrass(RenderModule& renderModule)
    {
        SceneManager& sceneManager = DuckingEngine::getInstance().getSceneManagerWritable();
        const SceneManager::Grass& grass = sceneManager.getGrass();
        if (grass._indexBuffer == nullptr)
            return;

        const float3 camera = Camera::gMainCamera->get_worldTransform().get_translation();
        const SceneManager::Terrain& terrain = sceneManager.getTerrainWritable();
        const TerrainStreamingConstants& streaming = terrain._streamingConstants;
        const float mapMinX = Math::max(grass._grassMapOriginX, streaming._terrainOriginWorldX + streaming._terrainMinimumSampleX * streaming._terrainSampleWorldSpacing);
        const float mapMinZ = Math::max(grass._grassMapOriginZ, streaming._terrainOriginWorldZ + streaming._terrainMinimumSampleZ * streaming._terrainSampleWorldSpacing);
        const float mapMaxX = Math::min(grass._grassMapOriginX + grass._grassMapWidth, streaming._terrainOriginWorldX + (streaming._terrainMinimumSampleX + int32(streaming._terrainCellCountX)) * streaming._terrainSampleWorldSpacing);
        const float mapMaxZ = Math::min(grass._grassMapOriginZ + grass._grassMapDepth, streaming._terrainOriginWorldZ + (streaming._terrainMinimumSampleZ + int32(streaming._terrainCellCountZ)) * streaming._terrainSampleWorldSpacing);
        constexpr float tileMeters = GRASS_TILE_METERS;
        constexpr float maxDistance = GRASS_LOD5_END;
        const float maxGrassY = streaming._terrainBaseWorldHeight + streaming._terrainWorldHeightRange + 1.2f;
        int (*const tileAt)(float) = [](float position) { return static_cast<int>(Math::floor(position / GRASS_TILE_METERS)); };
        const float minX = Math::max(mapMinX, camera.x - maxDistance);
        const float minZ = Math::max(mapMinZ, camera.z - maxDistance);
        const float maxX = Math::min(mapMaxX, camera.x + maxDistance);
        const float maxZ = Math::min(mapMaxZ, camera.z + maxDistance);
        if (minX >= maxX || minZ >= maxZ)
            return;

        DirectX::XMMATRIX (*const toDirectXMatrix)(const float4x4&) = [](const float4x4& matrix)
        {
            return DirectX::XMMATRIX(
                matrix._11, matrix._12, matrix._13, matrix._14,
                matrix._21, matrix._22, matrix._23, matrix._24,
                matrix._31, matrix._32, matrix._33, matrix._34,
                matrix._41, matrix._42, matrix._43, matrix._44);
        };
        DirectX::BoundingFrustum viewFrustum;
        // Grass already has a finite distance budget. Build its culling volume
        // explicitly: unprojecting depth zero from infinite reversed Z has w=0.
        viewFrustum.RightSlope = 1.0f / _sceneConstantBufferData._cameraProjectionMatrix._11;
        viewFrustum.LeftSlope = -viewFrustum.RightSlope;
        viewFrustum.TopSlope = 1.0f / _sceneConstantBufferData._cameraProjectionMatrix._22;
        viewFrustum.BottomSlope = -viewFrustum.TopSlope;
        viewFrustum.Near = _sceneConstantBufferData._nearDistance;
        viewFrustum.Far = maxDistance + 2.0f * maxGrassY + 4.0f * tileMeters;
        DirectX::BoundingFrustum worldFrustum;
        viewFrustum.Transform(worldFrustum, toDirectXMatrix(_sceneConstantBufferData._cameraWorldMatrix));

        constexpr float lodEnds[] = { GRASS_LOD0_END, GRASS_LOD1_END, GRASS_LOD2_END, GRASS_LOD3_END, GRASS_LOD4_END, GRASS_LOD5_END };
        const int firstTileX = tileAt(minX);
        const int lastTileX = tileAt(maxX);
        const int firstTileZ = tileAt(minZ);
        const int lastTileZ = tileAt(maxZ);
        constexpr float bladeOverhang = 1.2f;
        const double grassCellMeters = double(GRASS_TILE_METERS) / grass._tileGridSide;
        const double cameraAnchorWorldX = streaming._terrainOriginWorldX + double(streaming._terrainCameraAnchorSampleX) * streaming._terrainSampleWorldSpacing;
        const double cameraAnchorWorldZ = streaming._terrainOriginWorldZ + double(streaming._terrainCameraAnchorSampleZ) * streaming._terrainSampleWorldSpacing;
        const int32 grassAnchorX = static_cast<int32>(std::floor(cameraAnchorWorldX / grassCellMeters));
        const int32 grassAnchorZ = static_cast<int32>(std::floor(cameraAnchorWorldZ / grassCellMeters));
        const float grassOffsetX = static_cast<float>(cameraAnchorWorldX - double(grassAnchorX) * grassCellMeters);
        const float grassOffsetZ = static_cast<float>(cameraAnchorWorldZ - double(grassAnchorZ) * grassCellMeters);
        RenderModule& currentRenderModule = renderModule;
        startPipeline("GrassPatchPipeline");
        setConstantBuffer("SceneConstantBuffer", _sceneConstantBuffer);
        setConstantBuffer("TerrainStreamingConstants", terrain._streamingBuffer);
        setRootConstantParameter("_grassPlacementTexture", grass._placementTexture->getSRV());
        setRootConstantParameter("_grassAnchorX", grassAnchorX);
        setRootConstantParameter("_grassAnchorZ", grassAnchorZ);
        setRootConstantParameter("_grassOffsetX", grassOffsetX);
        setRootConstantParameter("_grassOffsetZ", grassOffsetZ);
        setRootConstantParameter("_grassTileGridSide", grass._tileGridSide);
        setRootConstantParameter("_grassMapOriginX", grass._grassMapOriginX);
        setRootConstantParameter("_grassMapOriginZ", grass._grassMapOriginZ);
        setRootConstantParameter("_grassMapWidth", grass._grassMapWidth);
        setRootConstantParameter("_grassMapDepth", grass._grassMapDepth);
        setRootConstantParameter("_grassHeightMaskStrength", grass._grassHeightMaskStrength);
        setRootConstantParameter("_grassAlbedoScale", grass._grassAlbedoScale);
        renderModule.setIndexBuffer(grass._indexBufferView.get());
        for (int tileZ = firstTileZ; tileZ <= lastTileZ; ++tileZ)
        {
            for (int tileX = firstTileX; tileX <= lastTileX; ++tileX)
            {
                const float x = tileX * tileMeters;
                const float z = tileZ * tileMeters;
                const float dx = camera.x - Math::clamp(camera.x, x, x + tileMeters);
                const float dy = camera.y - Math::clamp(camera.y, 0.0f, maxGrassY);
                const float dz = camera.z - Math::clamp(camera.z, z, z + tileMeters);
                const float distanceSquared = dx * dx + dy * dy + dz * dz;
                if (distanceSquared >= maxDistance * maxDistance)
                    continue;

                const DirectX::BoundingBox bounds(
                    DirectX::XMFLOAT3(x + 0.5f * tileMeters, 0.5f * maxGrassY, z + 0.5f * tileMeters),
                    DirectX::XMFLOAT3(0.5f * tileMeters + bladeOverhang, 0.5f * maxGrassY, 0.5f * tileMeters + bladeOverhang));
                if (worldFrustum.Intersects(bounds) == false)
                    continue;

                uint32 lod = 0;
                while (distanceSquared >= lodEnds[lod] * lodEnds[lod])
                    ++lod;
                const uint32 stride = 1u << lod;
                const uint32 gridSide = grass._tileGridSide / stride;
                setRootConstantParameter("_grassTileX", tileX);
                setRootConstantParameter("_grassTileZ", tileZ);
                setRootConstantParameter("_grassCellStride", stride);
                renderModule.drawIndexedInstanced(SceneManager::Grass::GRASS_INDEX_COUNT, gridSide * gridSide, 0, 0, 0);
            }
        }
        endPipeline();
    }

	void SceneRenderer::updateCloudNoise(RenderModule& renderModule)
	{
		if (_cloudNoiseValid || _cloudConstantBufferData._cloudEnabled == 0u)
			return;

		startRenderPass(renderModule, *_cloudNoisePass);
		startPipeline("CloudVolumeNoisePipeline");
		renderModule.resourceBarrierTransition(_cloudNoise, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		setRootConstantParameter("_cloudNoiseUav", _cloudNoise->getUAV());
		renderModule.dispatch(DK_CLOUD_NOISE_SIZE, DK_CLOUD_NOISE_SIZE, DK_CLOUD_NOISE_SIZE);
		renderModule.resourceBarrierTransition(_cloudNoise, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		endPipeline();

		startPipeline("CloudWeatherPipeline");
		renderModule.resourceBarrierTransition(_cloudWeather, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		setRootConstantParameter("_cloudWeatherUav", _cloudWeather->getUAV());
		renderModule.dispatch(DK_CLOUD_WEATHER_SIZE, DK_CLOUD_WEATHER_SIZE, 1);
		renderModule.resourceBarrierTransition(_cloudWeather, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		endPipeline();
		endRenderPass();

		_cloudNoiseValid = true;
	}

	bool SceneRenderer::createCloudSkyTextures(RenderModule& renderModule, const uint32 width, const uint32 height)
	{
		// 첫 프레임에는 읽을 이전 결과가 없지만, 모든 프레임이 같은 상태에서 시작하도록 읽기 상태로 만든다.
		const D3D12_RESOURCE_STATES readState = static_cast<D3D12_RESOURCE_STATES>(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		for (uint32 i = 0; i < DK_COUNT_OF(_cloudSkyRadiance); ++i)
		{
			_cloudSkyRadiance[i] = renderModule.createTexture(DK_DEBUG_NAME(i == 0 ? "CloudSkyRadiance0" : "CloudSkyRadiance1"), width, height, nullptr, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, readState, true, true);
			_cloudSkyTransmittance[i] = renderModule.createTexture(DK_DEBUG_NAME(i == 0 ? "CloudSkyTransmittance0" : "CloudSkyTransmittance1"), width, height, nullptr, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, readState, true, true);
			if (_cloudSkyRadiance[i] == nullptr || _cloudSkyTransmittance[i] == nullptr)
				return false;
		}
		return true;
	}

	void SceneRenderer::updateCloudSky(RenderModule& renderModule, const ITextureRef& sceneDepth)
	{
		if (_cloudConstantBufferData._cloudTemporalEnabled == 0u)
		{
			_cloudConstantBufferData._cloudHistoryValid = 0u;
			return;
		}

		// 짝수·홀수 프레임이 번갈아 쓰고 읽는다. 이전 프레임 결과가 읽는 쪽이다.
		const uint32 writeIndex = _cloudConstantBufferData._cloudFrameCounter & 1u;
		const uint32 historyIndex = writeIndex ^ 1u;
		const D3D12_RESOURCE_STATES readState = static_cast<D3D12_RESOURCE_STATES>(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		startRenderPass(renderModule, *_cloudSkyPass);
		startPipelinePermutation("AtmosphereCloudSkyPipeline", static_cast<uint32>(_atmosphereQuality));
		{
			renderModule.resourceBarrierTransition(_cloudSkyRadiance[writeIndex], D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
			renderModule.resourceBarrierTransition(_cloudSkyTransmittance[writeIndex], D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
			renderModule.resourceBarrierTransition(sceneDepth->getTextureBuffer(), readState);
			setConstantBuffer("SceneConstantBuffer", _sceneConstantBuffer);
			setConstantBuffer("AtmosphereConstantBuffer", _atmosphereConstantBuffer);
			setConstantBuffer("ShadowCascadeConstantBuffer", _shadowCascadeConstantBuffer);
			setConstantBuffer("CloudConstantBuffer", _cloudConstantBuffer);
			setRootConstantParameter("_cloudSkyHistoryRadianceIndex", _cloudSkyRadiance[historyIndex]->getSRV());
			setRootConstantParameter("_cloudSkyHistoryTransmittanceIndex", _cloudSkyTransmittance[historyIndex]->getSRV());
			setRootConstantParameter("_cloudSkyRadianceUav", _cloudSkyRadiance[writeIndex]->getUAV());
			setRootConstantParameter("_cloudSkyTransmittanceUav", _cloudSkyTransmittance[writeIndex]->getUAV());
			setRootConstantParameter("_sceneDepthIndex", sceneDepth->getSRV());
			renderModule.dispatch(_cloudConstantBufferData._cloudSkyResolution[0], _cloudConstantBufferData._cloudSkyResolution[1], 1u);
			renderModule.resourceBarrierTransition(_cloudSkyRadiance[writeIndex], readState);
			renderModule.resourceBarrierTransition(_cloudSkyTransmittance[writeIndex], readState);
		}
		endPipeline();
		endRenderPass();

		// 다음 프레임부터 이번 결과를 이전 프레임 결과로 쓸 수 있다.
		_cloudConstantBufferData._cloudHistoryValid = 1u;
	}

	void SceneRenderer::updateCloudShadows(RenderModule& renderModule)
	{
		if (_cloudConstantBufferData._cloudShadowEnabled == 0u)
			return;

		startRenderPass(renderModule, *_cloudShadowPass);
		startPipeline("AtmosphereCloudShadowPipeline");
		renderModule.resourceBarrierTransition(_cloudShadow, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		setConstantBuffer("SceneConstantBuffer", _sceneConstantBuffer);
		setConstantBuffer("AtmosphereConstantBuffer", _atmosphereConstantBuffer);
		setConstantBuffer("CloudConstantBuffer", _cloudConstantBuffer);
		setRootConstantParameter("_cloudShadowUav", _cloudShadow->getUAV());
		renderModule.dispatch(DK_CLOUD_SHADOW_SIZE, DK_CLOUD_SHADOW_SIZE, 1u);
		renderModule.resourceBarrierTransition(_cloudShadow, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		endPipeline();
		endRenderPass();
	}

	void SceneRenderer::updateAtmosphereTransmittanceLut()
	{
		const AtmosphereConstantBuffer& p = _atmosphereConstantBufferData;
		const AtmosphereConstantBuffer& previous = _cachedAtmosphereLutParameters;
		const bool dirty = _atmosphereLutValid == false
			|| memcmp(p._absorptionLayers, previous._absorptionLayers, sizeof(p._absorptionLayers)) != 0
			|| p._densityReferenceRadius != previous._densityReferenceRadius
			|| p._densityTransitionRadius != previous._densityTransitionRadius
			|| p._atmosphereRadius != previous._atmosphereRadius
			|| p._rayleighHeight != previous._rayleighHeight
			|| p._mieHeight != previous._mieHeight
			|| p._scatteringScale != previous._scatteringScale
            || p._rayleighScale != previous._rayleighScale
            || p._mieScale != previous._mieScale
            || p._mieAbsorptionScale != previous._mieAbsorptionScale
            || p._opticalNodeBudget != previous._opticalNodeBudget
			|| p._integrationRelativeTolerance != previous._integrationRelativeTolerance
			|| p._integrationMaxDepth != previous._integrationMaxDepth
			|| p._opticalDepthPointCount != previous._opticalDepthPointCount;
		if (dirty == false)
			return;

		RenderModule& renderModule = DuckingEngine::getInstance().GetRenderModuleWritable();
        startRenderPass(renderModule, *_transmittancePass);
		{
			startPipeline("AtmosphereTransmittancePipeline");
			{
				renderModule.resourceBarrierTransition(_atmosphereTransmittanceLut, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
				setConstantBuffer("AtmosphereConstantBuffer", _atmosphereConstantBuffer);
				setRootConstantParameter("_atmosphereLutUav", _atmosphereTransmittanceLut->getUAV());
				// RenderModule::dispatch accepts thread counts, not group counts.
				renderModule.dispatch(kAtmosphereLutWidth, kAtmosphereLutHeight, 1);
				renderModule.resourceBarrierTransition(_atmosphereTransmittanceLut, static_cast<D3D12_RESOURCE_STATES>(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE));
			}
			endPipeline();
		}
		endRenderPass();

		_skyLightingValid = false;
        _multipleScatteringValid = false;
		_cachedAtmosphereLutParameters = p;
		_atmosphereLutValid = true;
	}

    void SceneRenderer::updateAtmosphereMultipleScattering()
    {
        const AtmosphereConstantBuffer& p = _atmosphereConstantBufferData;
        if (p._multipleScatteringStrength <= 0.0f || p._multipleScatteringMaxOrder <= 1u)
			return;
        if (_multipleScatteringValid && p._mieAnisotropy == _cachedMultipleAnisotropy && p._multipleScatteringMaxOrder == _cachedMultipleMaxOrder)
			return;

        RenderModule& rm = DuckingEngine::getInstance().GetRenderModuleWritable();
        startRenderPass(rm, *_multipleScatteringPass);
        for (uint32 iteration = 0; iteration < p._multipleScatteringMaxOrder - 1u; ++iteration)
        {
			const uint32 output = iteration & 1u;
			const uint32 input = output ^ 1u;
            startPipeline("AtmosphereMultipleScatteringPipeline");
			{
				rm.resourceBarrierTransition(_multipleScatteringLut[output], D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
				setConstantBuffer("AtmosphereConstantBuffer", _atmosphereConstantBuffer);
				setRootConstantParameter("_multipleOutputUav", _multipleScatteringLut[output]->getUAV());
				setRootConstantParameter("_multipleInputSrv", _multipleScatteringLut[input]->getSRV());
				setRootConstantParameter("_multipleIteration", iteration);
				rm.dispatch(ATMOSPHERE_MULTIPLESCATTERING_WIDTH, ATMOSPHERE_MULTIPLESCATTERING_HEIGHT, 1);
				rm.resourceBarrierTransition(_multipleScatteringLut[output], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
			}
            endPipeline();
        }
        const uint32 final = (p._multipleScatteringMaxOrder - 2u) & 1u;
        rm.resourceBarrierTransition(_multipleScatteringLut[final], static_cast<D3D12_RESOURCE_STATES>(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE));
        endRenderPass();

        _cachedMultipleAnisotropy = p._mieAnisotropy;
        _cachedMultipleMaxOrder = p._multipleScatteringMaxOrder;
        _multipleScatteringValid = true;
        _skyLightingValid = false;
    }

    void SceneRenderer::updateAtmosphereSkyLighting()
    {
        const AtmosphereConstantBuffer& p = _atmosphereConstantBufferData;
        const AtmosphereConstantBuffer& old = _cachedSkyParameters;
        const ShadowCascadeConstantBuffer& shadowCascades = _shadowCascadeConstantBufferData;
        const float3 position = Camera::gMainCamera->get_worldTransform().get_translation();
        bool dirty = _skyLightingValid == false || p._multipleScatteringStrength != old._multipleScatteringStrength
            || p._multipleScatteringMaxOrder != old._multipleScatteringMaxOrder || p._surfaceBounceStrength != old._surfaceBounceStrength
            || shadowCascades._shadowCascadesEnabled != _cachedSkyShadowCascadesEnabled || shadowCascades._shadowStrength != _cachedSkyShadowStrength
            || p._sunDegree != old._sunDegree
            || p._sunIrradiance != old._sunIrradiance || p._mieAnisotropy != old._mieAnisotropy;
        for (uint32 i = 0; i < 3; ++i)
            dirty = dirty || p._sunColor[i] != old._sunColor[i] || p._planetCentre[i] != old._planetCentre[i];
        dirty = dirty || position.x != _cachedSkyPosition[0] || position.y != _cachedSkyPosition[1] || position.z != _cachedSkyPosition[2];
        // 구름은 바람과 시간에 따라 매 프레임 움직이므로 켜져 있으면 probe도 매 프레임 갱신한다.
        dirty = dirty || _cloudConstantBufferData._cloudEnabled != 0u;
        if (dirty == false)
			return;

        RenderModule& rm = DuckingEngine::getInstance().GetRenderModuleWritable();
        startRenderPass(rm, *_skyLightingPass);
		{
			startPipeline("AtmosphereSkyRadiancePipeline");
			{
				rm.resourceBarrierTransition(_skyRadiance, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
				setConstantBuffer("SceneConstantBuffer", _sceneConstantBuffer);
				setConstantBuffer("AtmosphereConstantBuffer", _atmosphereConstantBuffer);
				setConstantBuffer("ShadowCascadeConstantBuffer", _shadowCascadeConstantBuffer);
				setConstantBuffer("CloudConstantBuffer", _cloudConstantBuffer);
				setRootConstantParameter("_skyOutputUav", _skyRadiance->getUAV());
				rm.dispatch(SKY_WIDTH, SKY_HEIGHT, 1);
				rm.resourceBarrierTransition(_skyRadiance, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
			}
			endPipeline();
			startPipeline("AtmosphereSkyFilterPipeline");
			{
				rm.resourceBarrierTransition(_skyFiltered, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
				setConstantBuffer("AtmosphereConstantBuffer", _atmosphereConstantBuffer);
				setRootConstantParameter("_skyOutputUav", _skyFiltered->getUAV());
				rm.dispatch(SKY_WIDTH, SKY_HEIGHT * SKY_BANDS, 1);
				rm.resourceBarrierTransition(_skyFiltered, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
			}
			endPipeline();
		}
        endRenderPass();

        _cachedSkyParameters = p;
        _cachedSkyShadowCascadesEnabled = shadowCascades._shadowCascadesEnabled;
        _cachedSkyShadowStrength = shadowCascades._shadowStrength;
        _cachedSkyPosition[0] = position.x; _cachedSkyPosition[1] = position.y; _cachedSkyPosition[2] = position.z;
        _skyLightingValid = true;
    }

	bool SceneRenderer::playEffect(const DKString& effectPath, const float3& positionWorld, const float3& directionWorld)
	{
		const Ref<const EffectResource> resource = DuckingEngine::getInstance().GetResourceManagerWritable().loadEffect(effectPath);
		if (resource == nullptr)
			return false;

		if (resource->_isRibbon || directionWorld.length() == 0.0f)
		{
			DK_ASSERT_LOG(false, "Point effect requires a direction and a non-ribbon resource: %s", effectPath.c_str());
			return false;
		}
		EffectPlayback& effect = _effects.emplace_back();
		effect._resource = resource;
		effect._positionWorld = positionWorld;
		effect._seed = ++_effectSeed;
		effect._directionWorld = directionWorld;
		effect._directionWorld.normalize();
		return true;
	}

	uint32 SceneRenderer::beginRibbon(const DKString& effectPath, const float3& innerWorld, const float3& outerWorld)
	{
		const Ref<const EffectResource> resource = DuckingEngine::getInstance().GetResourceManagerWritable().loadEffect(effectPath);
		if (resource == nullptr || resource->_isRibbon == false)
		{
			DK_ASSERT_LOG(false, "Expected ribbon resource: %s", effectPath.c_str());
			return 0;
		}
		EffectPlayback& effect = _effects.emplace_back();
		effect._resource = resource;
		effect._positionWorld = (innerWorld + outerWorld) * 0.5f;
		effect._seed = ++_effectSeed;
		effect._ribbonSamples.push_back({ innerWorld, 0.0f, outerWorld });
		return effect._seed;
	}

	bool SceneRenderer::appendRibbonSample(uint32 ribbonId, const float3& innerWorld, const float3& outerWorld, float ageSeconds)
	{
		for (EffectPlayback& effect : _effects)
		{
			if (effect._seed != ribbonId || effect._resource->_isRibbon == false)
				continue;
			const float ageRatio = ageSeconds / effect._resource->_durationSeconds;
			if (ageRatio < 0.0f || ageRatio > effect._ribbonSamples.back()._ageRatio)
			{
				DK_ASSERT_LOG(false, "Ribbon samples must be submitted in chronological order");
				return false;
			}
			effect._ribbonSamples.push_back({ innerWorld, ageRatio, outerWorld });
			effect._positionWorld = (innerWorld + outerWorld) * 0.5f;
			return true;
		}
		return false;
	}

	void SceneRenderer::prepareRibbons(RenderModule& renderModule, float deltaTime)
	{
#if defined(USE_IMGUI)
		if (_ribbonPreviewSeconds >= 0.0f)
		{
			// 애니메이션 없이도 같은 경로를 검증하도록 0.3초 동안 카메라 앞의 호를 120Hz로 표본화한다.
			constexpr float durationSeconds = 0.3f;
			constexpr uint32 segmentCount = 36;
			while (_ribbonPreviewSampleIndex <= segmentCount)
			{
				const float ratio = float(_ribbonPreviewSampleIndex) / segmentCount;
				const float sampleSeconds = ratio * durationSeconds;
				if (sampleSeconds > _ribbonPreviewSeconds)
					break;
				const float angle = (ratio * ratio * (3.0f - 2.0f * ratio) - 0.5f) * 2.9f;
				const float sinAngle = Math::sin(angle);
				const float cosAngle = Math::cos(angle);
				const float3 radial(sinAngle, cosAngle * 0.72f - sinAngle * 0.42f, -cosAngle * 0.55f);
				const float3 center(0.0f, -0.72f, 4.35f);
				const float3 innerWorld = _ribbonPreviewCamera.get_translation() + (center + radial * 0.82f) * _ribbonPreviewCamera.get_rotation();
				const float3 outerWorld = _ribbonPreviewCamera.get_translation() + (center + radial * 1.86f) * _ribbonPreviewCamera.get_rotation();
				if (_ribbonPreviewSampleIndex == 0)
					_ribbonPreviewId = beginRibbon("Effect/SwordTrail.xml", innerWorld, outerWorld);
				else
					appendRibbonSample(_ribbonPreviewId, innerWorld, outerWorld, _ribbonPreviewSeconds - sampleSeconds);
				++_ribbonPreviewSampleIndex;
			}
			_ribbonPreviewSeconds = _ribbonPreviewSampleIndex > segmentCount ? -1.0f : _ribbonPreviewSeconds + deltaTime;
		}
#endif
		uint32 sampleCount = 0;
		for (EffectPlayback& effect : _effects)
		{
			if (effect._resource->_isRibbon == false)
				continue;
			// 수명 경계에서 꼬리가 끊기지 않도록 경계 직전 표본을 하나 남긴다.
			DKVector<RibbonSample>& samples = effect._ribbonSamples;
			size_t first = 0;
			while (first + 1 < samples.size() && samples[first + 1]._ageRatio >= 1.0f)
				++first;
			samples.erase(samples.begin(), samples.begin() + first);
			effect._ribbonSampleIndex = sampleCount;
			sampleCount += static_cast<uint32>(samples.size());
		}
		if (sampleCount == 0)
			return;
		if (sampleCount > _ribbonUpload.size())
		{
			_ribbonUpload.resize(Math::max(sampleCount, static_cast<uint32>(_ribbonUpload.size() * 2)));
			_ribbonSampleBuffer = renderModule.createUploadBuffer(static_cast<uint32>(_ribbonUpload.size() * sizeof(RibbonSample)), DK_DEBUG_NAME(L"RibbonSamples"));
			DK_ASSERT_LOG(_ribbonSampleBuffer != nullptr, "Ribbon upload allocation failed");
		}
		for (const EffectPlayback& effect : _effects)
		{
			if (effect._resource->_isRibbon)
				DK::memcpy(_ribbonUpload.data() + effect._ribbonSampleIndex, effect._ribbonSamples.data(), effect._ribbonSamples.size() * sizeof(RibbonSample));
		}
		_ribbonSampleBuffer->upload(_ribbonUpload.data());
	}

	void SceneRenderer::playHitEffect(const float3& hitPositionWorld) noexcept
	{
		// 기존 피격 호출과 F2 미리보기는 기본 패링 리소스를 사용한다.
		playEffect("Effect/Parry.xml", hitPositionWorld);
	}

	void SceneRenderer::updateRender(const float deltaTime) noexcept
	{
		RenderModule& renderModule = DuckingEngine::getInstance().GetRenderModuleWritable();
		prepareRibbons(renderModule, deltaTime);
		renderModule.preRender();

		updateCloudNoise(renderModule);
		updateCloudShadows(renderModule);
		updateAtmosphereTransmittanceLut();
        updateAtmosphereMultipleScattering();
        updateSurfaceTransport();
        updateAtmosphereSkyLighting();

        //RaytracingRenderer& raytracingRenderer = DuckingEngine::getInstance().GetRaytracingRendererWritable();
        //const bool raytraced = raytracingRenderer.updateRaytracingRenderer(renderModule);
        //if (raytraced)
        //    raytracingRenderer.dispatchRay(renderModule, _sceneConstantBuffer);
        //if (!raytraced)
		const RenderPassTargets& gbuffer = _mainGeometryPass->_binding._target->_targets;
		const ITextureRef& lighting = _gbufferResolvePass->_binding._target->_targets._colors[0]._texture;
		const ITextureRef& ambientOcclusion = _ambientOcclusionPass->_binding._target->_targets._colors[0]._texture;
		const ITextureRef& atmosphere = _atmospherePass->_binding._target->_targets._colors[0]._texture;
		const ITextureRef& horizontal = _bloomHorizontalPass->_binding._target->_targets._colors[0]._texture;
		const ITextureRef& vertical = _bloomVerticalPass->_binding._target->_targets._colors[0]._texture;
        {
		if (_renderLocalScene)
		{
		startRenderPass(renderModule, *_oceanPass);
		{
			SceneManager& sceneManager = DuckingEngine::getInstance().getSceneManagerWritable();
			SceneManager::Ocean& ocean = sceneManager.getOceanWritable();

			ITextureRef sourceTexture = ocean._ht[ocean._currentReadTextureIndex * kFrameCount];
			ITextureRef targetTexture = ocean._ht[ocean._currentReadTextureIndex * kFrameCount + 1];

			if (_oceanInitialSpectrumValid == false)
			{
				startPipeline("InitialSpectrum");
				{
					renderModule.resourceBarrierTransition(ocean._h0[0], D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
					setConstantBuffer("OceanParams", ocean._initialSpectrumConstantBuffer);
					renderModule.dispatch(DK_OCEAN_FFT_SIZE, DK_OCEAN_FFT_SIZE, 1);
				}
				endPipeline();

				renderModule.resourceBarrierTransition(ocean._h0[0], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

				_oceanInitialSpectrumValid = true;
			}

			startPipeline("UpdateSpectrum");
			{
				setConstantBuffer("OceanParams", ocean._initialSpectrumConstantBuffer);
				renderModule.resourceBarrierTransition(sourceTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
				renderModule.resourceBarrierTransition(targetTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
				renderModule.dispatch(DK_OCEAN_FFT_SIZE, DK_OCEAN_FFT_SIZE, 1);
			}
			endPipeline();

			renderModule.resourceBarrierTransition(sourceTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
			const uint32 stages = static_cast<uint32>(log2(static_cast<float>(DK_OCEAN_FFT_SIZE)));

			startPipeline("FFTButterflyHorizontal");
			{
				for (UINT stage = 0; stage < stages; ++stage)
				{
					setRootConstantParameter("_stage", stage);
					setRootConstantParameter("_sourceSRV", sourceTexture->getSRV());
					setRootConstantParameter("_targetUAV", targetTexture->getUAV());

					renderModule.dispatch(DK_OCEAN_FFT_SIZE, DK_OCEAN_FFT_SIZE, 1);
					renderModule.resourceBarrierTransition(sourceTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
					renderModule.resourceBarrierTransition(targetTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

					ITextureRef tempTexture = sourceTexture;
					sourceTexture = targetTexture;
					targetTexture = tempTexture;
				}
			}
			endPipeline();
			startPipeline("FFTButterflyVertical");
			{
				for (UINT stage = 0; stage < stages; ++stage)
				{
					setRootConstantParameter("_stage", stage);
					setRootConstantParameter("_sourceSRV", sourceTexture->getSRV());
					setRootConstantParameter("_targetUAV", targetTexture->getUAV());

						renderModule.dispatch(DK_OCEAN_FFT_SIZE, DK_OCEAN_FFT_SIZE, 1);
					renderModule.resourceBarrierTransition(sourceTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
					renderModule.resourceBarrierTransition(targetTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

					ITextureRef tempTexture = sourceTexture;
					sourceTexture = targetTexture;
					targetTexture = tempTexture;
				}
			}
			endPipeline();

			renderModule.resourceBarrierTransition(targetTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
			renderModule.resourceBarrierTransition(ocean._height[ocean._currentReadTextureIndex], D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

			startPipeline("Finalize");
			{
				setRootConstantParameter("_sourceSRV", sourceTexture->getSRV());
				setConstantBuffer("OceanParams", ocean._initialSpectrumConstantBuffer);
				renderModule.dispatch(DK_OCEAN_FFT_SIZE, DK_OCEAN_FFT_SIZE, 1);
			}
			endPipeline();

			renderModule.resourceBarrierTransition(ocean._height[ocean._currentReadTextureIndex], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
			renderModule.resourceBarrierTransition(ocean._normal[ocean._currentReadTextureIndex], D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

			startPipeline("ComputeOceanNormal");
			{
				setRootConstantParameter("_sourceSRV", ocean._height[ocean._currentReadTextureIndex]->getSRV());
				setConstantBuffer("OceanParams", ocean._initialSpectrumConstantBuffer);
				renderModule.dispatch(DK_OCEAN_FFT_SIZE, DK_OCEAN_FFT_SIZE, 1);
			}
			endPipeline();

			renderModule.resourceBarrierTransition(ocean._normal[ocean._currentReadTextureIndex], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

			startPipeline("RenderOcean");
			{
				setConstantBuffer("SceneConstantBuffer", _sceneConstantBuffer);
				setConstantBuffer("OceanParams", ocean._initialSpectrumConstantBuffer);

				renderModule.setVertexBuffers(0, 1, ocean._mesh._vertexBufferView.get());
				renderModule.setIndexBuffer(ocean._mesh._indexBufferView.get());
				renderModule.drawIndexedInstanced(static_cast<UINT>(ocean._mesh._indexCount), 1, 0, 0, 0);
			}
			endPipeline();

			ocean._currentReadTextureIndex = (ocean._currentReadTextureIndex + 1) % DK_COUNT_OF(ocean._h0);
		}
		endRenderPass();
		}

		// MainRender
		if (_renderLocalScene)
			renderModule.beginRenderPass(*_mainGeometryPass);
		else
			renderModule.beginRenderPass(*_mainGeometryClearPass);
		drawSceneGeometry(renderModule, _sceneConstantBuffer, _sceneConstantBufferData, true);
		if (_renderLocalScene)
			drawGrass(renderModule);
		renderModule.finishRenderPass();

		// 조명 단계에서 쓸 화면 공간 차폐를 GBuffer의 깊이와 법선으로 구한다.
		startRenderPass(renderModule, *_ambientOcclusionPass);
		{
			startPipeline("AmbientOcclusionPipeline");
			{
				for (uint32 i = 0; i < gbuffer._colorCount; ++i)
					renderModule.resourceBarrierTransition(gbuffer._colors[i]._texture->getTextureBuffer(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
				renderModule.resourceBarrierTransition(gbuffer._depth._texture->getTextureBuffer(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
				setRootConstantParameter("_normalRoughnessIndex", gbuffer._colors[1]._texture->getSRV());
				setRootConstantParameter("_depthIndex", gbuffer._depth._texture->getSRV());
				setConstantBuffer("SceneConstantBuffer", _sceneConstantBuffer);
				setConstantBuffer("AmbientOcclusionConstantBuffer", _ambientOcclusionConstantBuffer);
				SceneManager::PostProcess& postProcess = DuckingEngine::getInstance().getSceneManagerWritable().getPostProcessWritable();
				renderModule.setVertexBuffers(0, 1, postProcess._mesh._vertexBufferView.get());
				renderModule.setIndexBuffer(postProcess._mesh._indexBufferView.get());
				renderModule.drawIndexedInstanced(static_cast<UINT>(postProcess._mesh._indexCount), 1, 0, 0, 0);
			}
			endPipeline();
		}
		endRenderPass();

		// Resolve material attributes to HDR radiance before atmosphere and bloom.
        startRenderPass(renderModule, *_gbufferResolvePass);
		{
			startPipeline("GBufferPipeline");
			{
				renderModule.resourceBarrierTransition(ambientOcclusion->getTextureBuffer(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
				setRootConstantParameter("_ambientOcclusionIndex", ambientOcclusion->getSRV());
				setRootConstantParameter("_baseColorIndex", gbuffer._colors[0]._texture->getSRV());
				setRootConstantParameter("_normalRoughnessIndex", gbuffer._colors[1]._texture->getSRV());
				setRootConstantParameter("_materialIndex", gbuffer._colors[2]._texture->getSRV());
				setRootConstantParameter("_depthIndex", gbuffer._depth._texture->getSRV());
				const uint32 foliageTransmissionEnabled = _foliageTransmissionEnabled ? 1u : 0u;
				setRootConstantParameter("_foliageTransmissionEnabled", foliageTransmissionEnabled);
				setConstantBuffer("SceneConstantBuffer", _sceneConstantBuffer);
				setConstantBuffer("AtmosphereConstantBuffer", _atmosphereConstantBuffer);
				setConstantBuffer("ShadowCascadeConstantBuffer", _shadowCascadeConstantBuffer);
				setConstantBuffer("CloudConstantBuffer", _cloudConstantBuffer);
				setConstantBuffer("AmbientOcclusionConstantBuffer", _ambientOcclusionConstantBuffer);
				SceneManager::PostProcess& postProcess = DuckingEngine::getInstance().getSceneManagerWritable().getPostProcessWritable();
				renderModule.setVertexBuffers(0, 1, postProcess._mesh._vertexBufferView.get());
				renderModule.setIndexBuffer(postProcess._mesh._indexBufferView.get());
				renderModule.drawIndexedInstanced(static_cast<UINT>(postProcess._mesh._indexCount), 1, 0, 0, 0);
			}
			endPipeline();
		}
		endRenderPass();

		// 지형에 가려진 텍셀을 건너뛰도록 씬 깊이가 완성된 뒤에 구름 하늘을 적분한다.
		updateCloudSky(renderModule, gbuffer._depth._texture);

        startRenderPass(renderModule, *_atmospherePass);
		{
			SceneManager::PostProcess& postProcess = DuckingEngine::getInstance().getSceneManagerWritable().getPostProcessWritable();
			const uint32 indexCount = static_cast<uint32>(postProcess._mesh._indexCount);
			startPipelinePermutation("AtmospherePipeline", static_cast<uint32>(_atmosphereQuality));
			{
				setRootConstantParameter("_materialIndex", gbuffer._colors[2]._texture->getSRV());
				renderModule.resourceBarrierTransition(lighting->getTextureBuffer(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
				setRootConstantParameter("_lightingIndex", lighting->getSRV());
				setRootConstantParameter("_sceneDepthIndex", gbuffer._depth._texture->getSRV());
				if (_cloudConstantBufferData._cloudTemporalEnabled != 0u)
				{
					const uint32 cloudSkyWriteIndex = _cloudConstantBufferData._cloudFrameCounter & 1u;
					setRootConstantParameter("_cloudSkyRadianceIndex", _cloudSkyRadiance[cloudSkyWriteIndex]->getSRV());
					setRootConstantParameter("_cloudSkyTransmittanceIndex", _cloudSkyTransmittance[cloudSkyWriteIndex]->getSRV());
				}
				setConstantBuffer("SceneConstantBuffer", _sceneConstantBuffer);
				setConstantBuffer("AtmosphereConstantBuffer", _atmosphereConstantBuffer);
				setConstantBuffer("ShadowCascadeConstantBuffer", _shadowCascadeConstantBuffer);
				setConstantBuffer("CloudConstantBuffer", _cloudConstantBuffer);
				setConstantBuffer("AmbientOcclusionConstantBuffer", _ambientOcclusionConstantBuffer);

				renderModule.setVertexBuffers(0, 1, postProcess._mesh._vertexBufferView.get());
				renderModule.setIndexBuffer(postProcess._mesh._indexBufferView.get());
				renderModule.drawIndexedInstanced(indexCount, 1, 0, 0, 0);
			}
			endPipeline();
			if (_effects.empty() == false)
			{
				startPipeline("EffectPipeline");
				{
					setConstantBuffer("SceneConstantBuffer", _sceneConstantBuffer);
					setRootConstantParameter("_sceneDepthIndex", gbuffer._depth._texture->getSRV());
					setConstantBuffer("TerrainStreamingConstants", DuckingEngine::getInstance().getSceneManagerWritable().getTerrainWritable()._streamingBuffer);
					setShaderResourceView("_ribbonSamples", _ribbonSampleBuffer);
					// 역순으로 그릴 때 반투명 효과가 먼 곳부터 합성되도록 정렬한다.
					const float4x4& view = _sceneConstantBufferData._cameraWorldMatrixInv;
					std::sort(_effects.begin(), _effects.end(), [&view](const EffectPlayback& left, const EffectPlayback& right)
					{
						const float3 delta = left._positionWorld - right._positionWorld;
						return delta.x * view._13 + delta.y * view._23 + delta.z * view._33 < 0.0f;
					});
					for (size_t i = _effects.size(); i > 0; --i)
					{
						EffectPlayback& effect = _effects[i - 1];
						const EffectResource& resource = *effect._resource;
						setShaderResourceView("_effectLayers", resource._effectLayers);
						setRootConstantParameter("_positionWorldX", effect._positionWorld.x);
						setRootConstantParameter("_positionWorldY", effect._positionWorld.y);
						setRootConstantParameter("_positionWorldZ", effect._positionWorld.z);
						setRootConstantParameter("_directionWorldX", effect._directionWorld.x);
						setRootConstantParameter("_directionWorldY", effect._directionWorld.y);
						setRootConstantParameter("_directionWorldZ", effect._directionWorld.z);
						setRootConstantParameter("_ribbonSampleIndex", effect._ribbonSampleIndex);
						const uint32 sampleCount = static_cast<uint32>(effect._ribbonSamples.size());
						setRootConstantParameter("_ribbonSampleCount", sampleCount);
						setRootConstantParameter("_ageRatio", effect._ageRatio);
						setRootConstantParameter("_seed", effect._seed);
						setRootConstantParameter("_fadeStartRatio", resource._fadeStartRatio);
						const uint32 instanceCount = resource._isRibbon ? (sampleCount - 1) * DK_RIBBON_SUBDIVISION_COUNT : resource._instanceCount;
						if (instanceCount > 0)
							renderModule.drawIndexedInstanced(indexCount, instanceCount, 0, 0, 0);

						const float ageStep = deltaTime / resource._durationSeconds;
						for (RibbonSample& sample : effect._ribbonSamples)
							sample._ageRatio += ageStep;
						effect._ageRatio = resource._isRibbon ? effect._ribbonSamples.back()._ageRatio : effect._ageRatio + ageStep;
						if (effect._ageRatio >= 1.0f)
						{
							if (i != _effects.size())
								effect = DK::move(_effects.back());
							_effects.pop_back();
						}
					}
				}
				endPipeline();
			}
		}
		endRenderPass();
        }

        // The horizontal pass can reuse the lighting output after atmosphere has read it.
		if (_atmosphereConstantBufferData._bloomStrength > 0.0f)
		{
			SceneManager::PostProcess& postProcess = DuckingEngine::getInstance().getSceneManagerWritable().getPostProcessWritable();
			startRenderPass(renderModule, *_bloomHorizontalPass);
			startPipeline("BloomHorizontalPipeline");
			renderModule.resourceBarrierTransition(atmosphere->getTextureBuffer(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
			setRootConstantParameter("_bloomSourceIndex", atmosphere->getSRV());
			setConstantBuffer("SceneConstantBuffer", _sceneConstantBuffer);
			setConstantBuffer("AtmosphereConstantBuffer", _atmosphereConstantBuffer);
			renderModule.setVertexBuffers(0, 1, postProcess._mesh._vertexBufferView.get());
			renderModule.setIndexBuffer(postProcess._mesh._indexBufferView.get());
			renderModule.drawIndexedInstanced(static_cast<UINT>(postProcess._mesh._indexCount), 1, 0, 0, 0);
			endPipeline();
			endRenderPass();

			// The second bloom pass blurs vertically and composes with the original HDR output.
			startRenderPass(renderModule, *_bloomVerticalPass);
			startPipeline("BloomVerticalPipeline");
			renderModule.resourceBarrierTransition(horizontal->getTextureBuffer(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
			setRootConstantParameter("_bloomSourceIndex", horizontal->getSRV());
			setRootConstantParameter("_originalHdrIndex", atmosphere->getSRV());
			setConstantBuffer("SceneConstantBuffer", _sceneConstantBuffer);
			setConstantBuffer("AtmosphereConstantBuffer", _atmosphereConstantBuffer);
			renderModule.setVertexBuffers(0, 1, postProcess._mesh._vertexBufferView.get());
			renderModule.setIndexBuffer(postProcess._mesh._indexBufferView.get());
			renderModule.drawIndexedInstanced(static_cast<UINT>(postProcess._mesh._indexCount), 1, 0, 0, 0);
			endPipeline();
			endRenderPass();
		}

		startRenderPass(renderModule, *_finalOutputPass);
		{
			startPipeline("FinalOutputPipeline");
			{
				const ITextureRef& source = _atmosphereConstantBufferData._bloomStrength > 0.0f ? vertical : atmosphere;
				renderModule.resourceBarrierTransition(source->getTextureBuffer(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
				const uint32 outputSourceSRV = source->getSRV();
				setRootConstantParameter("_sourceTextureIndex", outputSourceSRV);
				setConstantBuffer("SceneConstantBuffer", _sceneConstantBuffer);
				setConstantBuffer("AtmosphereConstantBuffer", _atmosphereConstantBuffer);

				SceneManager& sceneManager = DuckingEngine::getInstance().getSceneManagerWritable();
				SceneManager::GBuffer& gBuffer = sceneManager.getGBufferWritable();

				renderModule.setVertexBuffers(0, 1, gBuffer._mesh._vertexBufferView.get());
				renderModule.setIndexBuffer(gBuffer._mesh._indexBufferView.get());
				renderModule.drawIndexedInstanced(static_cast<UINT>(gBuffer._mesh._indexCount), 1, 0, 0, 0);
			}
			endPipeline();
		}
		endRenderPass();
	}

	void SceneRenderer::endRender() const noexcept
	{
		DuckingEngine::getInstance().GetRenderModuleWritable().endRender();
	}
}
