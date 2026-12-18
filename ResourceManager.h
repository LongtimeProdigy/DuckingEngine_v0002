#pragma once

namespace DK
{
	struct EffectResource
	{
		IBufferRef _effectLayers;
		DKVector<ITextureRef> _textures;
		uint32 _instanceCount = 0;
		bool _isRibbon = false;
		float _durationSeconds = 0.0f;
		float _fadeStartRatio = 0.0f;
	};

	class ResourceManager
	{
	public:
		Ref<const EffectResource> loadEffect(const DKString& effectPath);
		const ModelPropertyRef loadModelProperty(const DKString& modelPropertyPath);

		const StaticMeshModelRef loadStaticMesh(const DKString& modelPath, const ModelPropertyRef& modelProperty);

		const SkinnedMeshModelRef loadSkinnedMesh(const DKString& modelPath, const ModelPropertyRef& modelProperty);
		const bool loadSkeleton(const DKString& skeletonPath, const SkinnedMeshModelRef& model, SkeletonRef& outSkeleton);
		const bool loadAnimation(const DKString& animationPath, AnimationRef& outAnimation);

	private:
		DKHashMap<uint64, Ref<const EffectResource>> _effectContainer;
		DKHashMap<uint64, StaticMeshModelRef> _staticMeshModelContainer;

		DKHashMap<uint64, ModelPropertyRef> _modelPropertyContainer;
		DKHashMap<uint64, SkinnedMeshModelRef> _skinnedMeshModelContainer;
		DKHashMap<uint64, SkeletonRef> _skeletonContainer;
		DKHashMap<uint64, AnimationRef> _animationContainer;
	};
}
