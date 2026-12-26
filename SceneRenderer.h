#pragma once

#include "Resource/Material/ShaderStructures.h"

#include "Material.h"

namespace DK
{
	struct IBuffer;
	class SkinnedMeshComponent;
    class RenderModule;
	struct RenderPass;
	struct RenderPassInstance;
	struct MaterialDefinition;
	struct EffectResource;

	class RaytracingRenderer;
	class Camera;
	enum class HardwareSpec : uint8;

	class SceneRenderer
	{
		friend class RaytracingRenderer;

	public:
		// Initialize
		bool initialize(HardwareSpec hardwareSpec);

		// Helper
		const MaterialDefinition* getMaterialDefinition(uint64 materialNameHash) const;
		const MaterialDefinition* getMaterialDefinition(const char* materialName) const { return getMaterialDefinition(StringUtil::hash(materialName)); }

		// Render
		void prepareShaderData(const float deltaTime) noexcept;
#if defined(USE_IMGUI)
		void renderUI(float deltaTime) noexcept;
#endif
		bool playEffect(const DKString& effectPath, const float3& positionWorld, const float3& directionWorld = float3::Right);
		uint32 beginRibbon(const DKString& effectPath, const float3& innerWorld, const float3& outerWorld);
		bool appendRibbonSample(uint32 ribbonId, const float3& innerWorld, const float3& outerWorld, float ageSeconds = 0.0f);
		void playHitEffect(const float3& hitPositionWorld) noexcept;
		void updateRender(float deltaTime) noexcept;
		void endRender() const noexcept;
		void updateAtmosphereCamera(Camera& camera) const noexcept;
        void setAbsorptionLayer(uint32 index, const AtmosphereAbsorptionLayer& layer)
        {
            DK_ASSERT_LOG(index < DK_COUNT_OF(_atmosphereConstantBufferData._absorptionLayers), "Invalid atmosphere absorption layer index: %u", index);
#if defined(_DK_DEBUG_)
            layer.validate(index);
#endif
            _atmosphereConstantBufferData._absorptionLayers[index] = layer;
        }

	private:
		bool initialize_createRenderPass();
		bool initialize_renderPassHandles();
		bool initialize_createMaterialDefinition();
		bool initialize_createSceneConstantBuffer();
		void updateCloudNoise(RenderModule& renderModule);
		void updateCloudShadows(RenderModule& renderModule);
		bool createCloudSkyTextures(RenderModule& renderModule, uint32 width, uint32 height);
		void updateCloudSky(RenderModule& renderModule, const ITextureRef& sceneDepth);
		void updateAtmosphereTransmittanceLut();
        void updateAtmosphereSkyLighting();
        void updateAtmosphereMultipleScattering();
        void prepareShadowCascades(const float3& cameraPosition, const float3& directionalLightDir, bool shadowCascadesEnabled);
        void renderShadowCascades(RenderModule& renderModule);
#if defined(_DK_DEBUG_)
		void validateShadowCascadeParameters() const;
#endif
        void updateSurfaceTransport();
        void drawSceneGeometry(RenderModule& renderModule, const IBufferRef& sceneConstants, const SceneConstantBuffer& sceneConstantsData, bool includeDebug);
        void drawGrass(RenderModule& renderModule);
		void prepareRibbons(RenderModule& renderModule, float deltaTime);
#if defined(USE_IMGUI)
		void drawStatsOverlay(float deltaTime, float positionY) noexcept;
#endif

	private:
        static constexpr uint32 kAtmosphereLutWidth = ATMOSPHERE_LUT_WIDTH;
        static constexpr uint32 kAtmosphereLutHeight = ATMOSPHERE_LUT_HEIGHT;

		DKHashMap<uint64, MaterialDefinition> _materialDefinitionMap;

		RenderPass* _cloudNoisePass = nullptr;
		RenderPass* _cloudShadowPass = nullptr;
		RenderPass* _cloudSkyPass = nullptr;
		RenderPass* _transmittancePass = nullptr;
		RenderPass* _multipleScatteringPass = nullptr;
		RenderPass* _surfaceBouncePass = nullptr;
		RenderPass* _skyLightingPass = nullptr;
		RenderPass* _oceanPass = nullptr;
		bool _oceanInitialSpectrumValid = false;
		RenderPass* _gbufferResolvePass = nullptr;
		RenderPass* _ambientOcclusionPass = nullptr;
		RenderPass* _atmospherePass = nullptr;
		RenderPass* _bloomHorizontalPass = nullptr;
		RenderPass* _bloomVerticalPass = nullptr;
		RenderPass* _finalOutputPass = nullptr;
		RenderPass* _mainGeometryPass = nullptr;
		const RenderPassInstance* _mainGeometryClearPass = nullptr;
		const RenderPassInstance* _shadowCascadePasses[DK_SHADOW_CASCADE_COUNT] = {};

        // Debug
#if defined(USE_IMGUI)
        bool _localGeometryEnabled = true;
		Transform _ribbonPreviewCamera;
		uint32 _ribbonPreviewId = 0;
		float _ribbonPreviewSeconds = -1.0f;
		uint32 _ribbonPreviewSampleIndex = 0;
		bool _statsOverlayEnabled = false;
		DKOptional<DKArray<double, 3>> _previousStatsCameraPositionWorld;
#endif
        float3 _localGeometryCentre = float3(0, 0, 0);
        float _localGeometryRadius = 50000.0f;

        // CPU Data
		bool _renderLocalScene = false;
		bool _foliageTransmissionEnabled = true;
		struct EffectPlayback
		{
			Ref<const EffectResource> _resource;
			float3 _positionWorld;
			uint32 _seed;
			float _ageRatio = 0.0f;
			float3 _directionWorld = float3::Right;
			DKVector<RibbonSample> _ribbonSamples;
			uint32 _ribbonSampleIndex = 0;
		};
		DKVector<RibbonSample> _ribbonUpload;
		IBufferRef _ribbonSampleBuffer;
		DKVector<EffectPlayback> _effects;
		uint32 _effectSeed = 0;

        // SceneConstant
		SceneConstantBuffer _sceneConstantBufferData;
		IBufferRef _sceneConstantBuffer = nullptr;

        CloudConstantBuffer _cloudConstantBufferData;
        IBufferRef _cloudConstantBuffer;
        ITextureRef _cloudNoise;
        ITextureRef _cloudWeather;
        ITextureRef _cloudShadow;
        ITextureRef _cloudSkyRadiance[2];       // 절반 해상도 구름 하늘의 산란광. 프레임마다 번갈아 쓰고 읽는다.
        ITextureRef _cloudSkyTransmittance[2];  // 절반 해상도 구름 하늘의 투과율
        bool _cloudNoiseValid = false;

        // Atmosphere
        enum class AtmosphereQuality : uint8
        {
            Production = 0,
            Low = 1
        };
        AtmosphereQuality _atmosphereQuality = AtmosphereQuality::Production;
        AtmosphereConstantBuffer _atmosphereConstantBufferData;
        IBufferRef _atmosphereConstantBuffer = nullptr;
        AtmosphereConstantBuffer _cachedSkyParameters;              // refresh flag를 설정하기 위한 prev저장용일뿐임
        uint32 _cachedSkyShadowCascadesEnabled = 0u;
        float _cachedSkyShadowStrength = 0.0f;
        float _cachedSkyPosition[3] = { 0, 0, 0 };                  // refresh flag를 설정하기 위한 prev저장용일뿐임
        //// LUT
        AtmosphereConstantBuffer _cachedAtmosphereLutParameters;    // refresh flag를 설정하기 위한 prev저장용일뿐임
        ITextureRef _atmosphereTransmittanceLut = nullptr;
        bool _atmosphereLutValid = false;
        //// Sky
        bool _skyLightingValid = false;
        ITextureRef _skyRadiance = nullptr;
        ITextureRef _skyFiltered = nullptr;
        //// mutli-scattering
        bool _multipleScatteringValid = false;
        float _cachedMultipleAnisotropy = 0;
        uint32 _cachedMultipleMaxOrder = 0;
        ITextureRef _multipleScatteringLut[2] = { nullptr, nullptr };

        // 그림자 캐스케이드
        ShadowCascadeConstantBuffer _shadowCascadeConstantBufferData;
        IBufferRef _shadowCascadeConstantBuffer = nullptr;
        // 환경광 차폐와 수관의 하늘 가림
        AmbientOcclusionConstantBuffer _ambientOcclusionConstantBufferData;
        IBufferRef _ambientOcclusionConstantBuffer;
        //// Surface
        bool _surfaceTransportValid = false;
        uint64 _lastSurfaceTransportUpdate = 0;
        AtmosphereConstantBuffer _cachedSurfaceParameters;          // refresh flag를 설정하기 위한 prev저장용일뿐임
        ShadowCascadeConstantBuffer _cachedShadowCascadeParameters;
        float _shadowCascadeMaxExtent = 2000.0f;
        float _shadowCascadeDepth = 8000.0f;
        IBufferRef _shadowCascadeSceneConstantBuffers[DK_SHADOW_CASCADE_COUNT];
        SceneConstantBuffer _shadowCascadeSceneConstantsData[DK_SHADOW_CASCADE_COUNT];
        uint32 _staticMeshDrawCount = 0;
        uint32 _staticMeshInstanceCount = 0;
        uint32 _staticMeshVisibleChunkCount = 0;
        uint32 _staticMeshTotalChunkCount = 0;
        uint64 _staticMeshTriangleCount = 0;
        ITextureRef _surfaceBounce = nullptr;
	};
}
