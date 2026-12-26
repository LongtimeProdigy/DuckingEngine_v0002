#include "stdafx.h"
#include "RaytracingRenderer.h"
#include "DuckingEngine.h"
#include "SceneObjectManager.h"
#include "SceneObject.h"
#include "StaticMeshComponent.h"
#include "Model.h"
#include "Material.h"

namespace DK
{
    const bool RaytracingRenderer::initialize(RenderModule* renderModule, uint32 width, uint32 height)
    {
        _supported = renderModule->supportsRaytracing();
        _pathTracingPass = renderModule->findRenderPass("PathTracing");
        const RenderPass* atmospherePass = renderModule->findRenderPass("AtmosphereRenderPass");
        if (_pathTracingPass == nullptr || atmospherePass == nullptr)
            return false;
        _displayTarget = atmospherePass->_binding._target;
        if (_supported == false)
            DK_LOG("DXR unavailable; using raster rendering.");
        return _displayTarget != nullptr;
    }

    bool RaytracingRenderer::updateRaytracingRenderer(RenderModule& renderModule)
    {
        if (_supported == false || RenderModule::kWidth == 0 || RenderModule::kHeight == 0)
            return false;

        DKVector<RaytracingGeometry> geometries;
        DKVector<ITextureRef> textures;
        const auto appendModel = [&](const StaticMeshModelRef& model, const float4x4& worldMatrix)
        {
            for (const StaticMeshModel::SubMeshType& submesh : model->get_subMeshArr())
            {
                const Material* material = submesh._material.get();
                if (submesh._indices.empty() || submesh._vertices.empty() || material == nullptr)
                    continue;
                if (material->get_materialNameHash() != StringUtil::hash("StaticMeshStandard") || material->_parameterBufferForCPU.size() != 8)
                    continue;
                if (geometries.size() == kRaytracingDescriptorCount)
                    return false;
                RaytracingGeometry geometry;
                geometry._vertices = submesh._vertexBuffer;
                geometry._indices = submesh._indexBuffer;
                geometry._material = material->get_parameterBufferForGPU();
                geometry._vertexCount = static_cast<uint32>(submesh._vertices.size());
                geometry._vertexStride = sizeof(StaticMeshVertex);
                geometry._indexCount = static_cast<uint32>(submesh._indices.size());
                geometry._materialStride = static_cast<uint32>(material->_parameterBufferForCPU.size());
                geometry._world = worldMatrix;
                geometries.push_back(DK::move(geometry));
                for (const Ptr<MaterialParameter>& parameter : material->_parameterArr)
                {
                    if (parameter->getType() == MaterialParameterType::TEXTURE)
                    {
                        ITextureRef texture = static_cast<const MaterialParameterTexture*>(parameter.get())->_value;
                        if (texture != nullptr)
                            textures.push_back(DK::move(texture));
                    }
                }
            }
            return true;
        };
        const SceneObjectManager& sceneObjectManager = DuckingEngine::getInstance().GetSceneObjectManager();
        for (const SceneObject& object : sceneObjectManager.getSceneObjects())
        {
            float4x4 worldMatrix;
            object.get_worldTransform().tofloat4x4(worldMatrix);
            for (const Ptr<Component>& component : object.getComponents())
            {
                const StaticMeshComponent* mesh = dynamic_cast<const StaticMeshComponent*>(component.get());
                if (mesh == nullptr || mesh->get_model() == nullptr)
                    continue;
                if (appendModel(mesh->get_model(), worldMatrix) == false)
                    return false;
            }
        }
        for (const StaticMeshInstanceBatch& batch : sceneObjectManager.getStaticMeshInstanceBatches())
        {
            // 같은 배치를 두 상세도로 등록하므로 레이트레이싱에는 전체 상세도만 넣는다.
            if (batch._minimumViewDistance > 0.0f)
                continue;
            for (const StaticMeshInstance& instance : batch._instances)
            {
                if (appendModel(batch._model, instance._worldMatrix) == false)
                    return false;
            }
        }
        if (geometries.empty())
            return false;

        bool changed = geometries.size() != _geometries.size();
        for (size_t i = 0; changed == false && i < geometries.size(); ++i)
        {
            const RaytracingGeometry& a = geometries[i];
            const RaytracingGeometry& b = _geometries[i];
            changed = a._vertices != b._vertices || a._indices != b._indices || a._material != b._material ||
                a._vertexCount != b._vertexCount || a._indexCount != b._indexCount ||
                a._vertexStride != b._vertexStride || a._materialStride != b._materialStride ||
                memcmp(&a._world, &b._world, sizeof(float4x4)) != 0;
        }
        bool texturesChanged = textures != _materialTextures;
        bool resized = _width != RenderModule::kWidth || _height != RenderModule::kHeight;
        if (changed || texturesChanged || resized)
            renderModule.waitAllGPU();

        const bool recreateTextures =
            resized ||
            _outputTexture == nullptr ||
            _outputAccumulateTexture == nullptr;

        if (changed || texturesChanged || recreateTextures)
            renderModule.waitAllGPU();

        if (recreateTextures)
        {
            _width = RenderModule::kWidth;
            _height = RenderModule::kHeight;

            _outputTexture.reset();
            _outputAccumulateTexture.reset();

            _outputTexture = renderModule.createTexture(
                DK_DEBUG_NAME("Raytracing Output"),
                _width, _height,
                static_cast<const byte*>(nullptr),
                _displayTarget->_definition._colors[0]._format,
                D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                false, true);

            if (_outputTexture == nullptr)
                return false;

            // 초기 데이터는 필요 없습니다.
            // 첫 DispatchRays에서 모든 픽셀을 덮어씁니다.
            _outputAccumulateTexture = renderModule.createTexture(
                DK_DEBUG_NAME("Raytracing Accumulation"),
                _width, _height,
                static_cast<const byte*>(nullptr),
                DXGI_FORMAT_R32G32B32A32_FLOAT,
                D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                false, true);

            if (_outputAccumulateTexture == nullptr)
                return false;
        }

        if (changed || texturesChanged || recreateTextures)
            resetAccumulation();

        if (changed || _scene._result == nullptr)
        {
            // Keep any successfully recorded builds alive even if a later allocation fails.
            _scene = RaytracingAccelerationStructure();
            if (renderModule.buildRaytracingScene(geometries, _scene) == false)
                return false;
            _geometries = DK::move(geometries);
        }
        _materialTextures = DK::move(textures);
        for (ITextureRef& texture : _materialTextures)
            renderModule.resourceBarrierTransition(texture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        return true;
    }

    void RaytracingRenderer::dispatchRay(RenderModule& renderModule, const IBufferRef& sceneConstants)
    {
        if (_outputTexture == nullptr || _outputAccumulateTexture == nullptr)
            return;

        renderModule.resourceBarrierTransition(_outputTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        renderModule.resourceBarrierTransition(_outputAccumulateTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        startRenderPass(renderModule, *_pathTracingPass);
        {
            startPipelinePermutation("BruteForce", static_cast<uint32>(_mode));
            {
                setConstantBuffer("SceneConstantBuffer", sceneConstants);

                setRootConstantParameter("_accumulateTextureUAV", _outputAccumulateTexture->getUAV());
                setRootConstantParameter("_targetUAV", _outputTexture->getUAV());
                setRootConstantParameter("_sampleCount", _sampleCount);
                setRootConstantParameter("_samplingMode", _samplingMode);
                setShaderResourceView("gTLAS", _scene._result);
                renderModule.dispatchRays(_width, _height);
                ++_sampleCount;
            }
            endPipeline();
        }
        endRenderPass();

        renderModule.copyTextureToRenderTarget(_outputTexture, *_displayTarget->_targets._colors[0]._texture);
    }
}
