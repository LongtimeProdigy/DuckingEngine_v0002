#pragma once

#include "PipelinePermutation.h"
#include "Resource/Material/ShaderBindings.h"

struct ID3D12Device8;
struct ID3D12RootSignature;
struct ID3D12PipelineState;
struct ID3D12Resource;
struct ID3D12CommandAllocator;
struct ID3D12GraphicsCommandList4;
enum D3D12_RESOURCE_STATES;
enum D3D12_RESOURCE_BARRIER_TYPE;
enum D3D12_HEAP_TYPE;
enum D3D_SHADER_MODEL;
struct ID3D12CommandQueue;
struct ID3D12Fence;
struct ID3D12QueryHeap;
struct ID3D12DescriptorHeap;
struct D3D12_CPU_DESCRIPTOR_HANDLE;
struct D3D12_VIEWPORT;
typedef RECT D3D12_RECT;
typedef UINT64 D3D12_GPU_VIRTUAL_ADDRESS;
struct IDXGISwapChain4;
struct D3D12Resource;
enum D3D12_PRIMITIVE_TOPOLOGY_TYPE;
struct D3D12_DISPATCH_RAYS_DESC;

namespace DK
{
	struct IBuffer;
	struct DKCommandList;
	class ShaderCompiler;
	struct ShaderResourceReflection;

	using TextureResourceViewType = uint32;

	struct RootConstant32BitParameter
	{
		uint64 _bufferNameHash = 0;
#if defined(_DK_DEBUG_)
		DKString _bufferName;
#endif
	};

	struct RootConstant32BitParameterBindingInfo
	{
		uint32 _rootParameterIndex;
		uint32 _offset;
	};

	enum class ShaderParameterType
	{
		Buffer,
		StructuredBuffer,
		RaytracingAccelerationStructure, 
		Count
	};

	struct ShaderParameter
	{
		ShaderParameterType _type = ShaderParameterType::Count;
		uint32 _register = -1;
		uint32 _space = 0;

		uint32 _rootParameterIndex = uint32 (-1);		// createRenderPass 시점에 설정 (나머지는 Resource로부터)
	};

	struct ShaderTableRange
	{
		uint64 _offset = 0;
		uint64 _size = 0;
		uint64 _stride = 0;
	};

	struct ShaderBindingTable
	{
		IBufferRef _buffer;
		ShaderTableRange _rayGeneration;
		ShaderTableRange _miss;
		ShaderTableRange _hitGroup;
	};

	struct RaytracingPipelineData
	{
		RenderResourcePtr<ID3D12StateObject> _stateObject;
		RenderResourcePtr<ID3D12StateObjectProperties> _properties;
		ShaderBindingTable _sbt;
	};

	struct RenderTarget;

	struct Pipeline
	{
	public:
		struct CreateInfo
		{
		public:
			struct LayoutInfo
			{
			public:
				enum class Type
				{
					UINT4,
					FLOAT2,
					FLOAT3,
					FLOAT4,
				};

				Type _type;
				DKString _name;
			};

			enum class FillMode
			{
				WIREFRAME,
				SOLID,
				COUNT
			};
			enum class CullMode
			{
				NONE,
				FRONT,
				BACK,
				COUNT
			};

#if defined(_DK_DEBUG_)
			DKString _pipelineName;
#endif

			DKString _primitiveTopologyType;
			bool _depthEnable = false;
			bool _premultipliedAlpha = false;
			const RenderTarget* _target = nullptr;
			FillMode _fillMode = FillMode::SOLID;
			CullMode _cullMode = CullMode::NONE;
			DKString _vertexShaderPath;
			DKString _vertexShaderEntry;
			DKString _pixelShaderPath;
			DKString _pixelShaderEntry;

			DKString _computeShaderPath;
			DKString _computeShaderEntry;

			DKString _raygenShaderPath;
			DKString _raygenEntry;
			DKString _missShaderPath;
			DKString _missEntry;
			DKString _closestShaderPath;
			DKString _closestEntry;
			DKString _hitGroupExport = "HitGroup";
			uint32 _maxPayloadSize = sizeof(float) * 4;
			uint32 _maxAttributeSize = sizeof(float) * 2;
			uint32 _maxTraceRecursionDepth = 1;

			DKVector<DKString> _defines;
			DKVector<LayoutInfo> _layout;
			DKVector<RootConstant32BitParameter> _rootConstant32BitParameter;
		};
		enum class Type : uint8
		{
			COMPUTE,
			GRAPHIC,
			RAYTRACING, 
			COUNT
		};

#if defined(_DK_DEBUG_)
		CreateInfo _createInfo;
		DKVector<uint64> _shaderHashes;
		uint64 _shaderBindingLayoutHash = 0;
#endif

		Type _type = Type::COUNT;

		// common
		RenderResourcePtr<ID3D12RootSignature> _rootSignature;
		// graphics/compute
		RenderResourcePtr<ID3D12PipelineState> _pipelineStateObject;
		// compute
		uint32 _threadGroupSize[3] = { 0, 0, 0 };
		RaytracingPipelineData _raytracing;

		D3D12_PRIMITIVE_TOPOLOGY_TYPE _primitiveTopologyType = static_cast<D3D12_PRIMITIVE_TOPOLOGY_TYPE>(0);
		DKHashMap<uint64, RootConstant32BitParameterBindingInfo> _rootConstant32BitParameterMap;
		DKHashMap<uint64, ShaderParameter> _shaderParameterMap;

		// Binding pointers are valid only until the next pipeline reload.
		dk_inline const RootConstant32BitParameterBindingInfo* getRootConstantParameter(const char* name) const { return getRootConstantParameter(StringUtil::hash(name)); }
		dk_inline const RootConstant32BitParameterBindingInfo* getRootConstantParameter(uint64 nameHash) const
		{
			DKHashMap<uint64, RootConstant32BitParameterBindingInfo>::const_iterator iter = _rootConstant32BitParameterMap.find(nameHash);
			DK_ASSERT_LOG(iter != _rootConstant32BitParameterMap.end(), "존재하지 않는 RootConstantParameter을 찾습니다.\nRootConstantParameterHash: %llu", nameHash);
#ifdef _DK_DEBUG_
			if (iter == _rootConstant32BitParameterMap.end())
				return nullptr;
#endif

			return &iter->second;
		}
		// Binding pointers are valid only until the next pipeline reload.
		dk_inline const ShaderParameter* getShaderParameter(const char* name) const { return getShaderParameter(StringUtil::hash(name)); }
		dk_inline const ShaderParameter* getShaderParameter(uint64 nameHash) const
		{
			DKHashMap<uint64, ShaderParameter>::const_iterator iter = _shaderParameterMap.find(nameHash);
			DK_ASSERT_LOG(iter != _shaderParameterMap.end(), "존재하지 않는 ShaderParameter을 찾습니다.\nShaderParameterHash: %llu", nameHash);
#ifdef _DK_DEBUG_
			if (iter == _shaderParameterMap.end())
				return nullptr;
#endif

			return &iter->second;
		}
	};

	struct RenderTargetDefinition
	{
		enum class Size : uint8 { Window, Fixed, SwapChain };

		struct Attachment
		{
#if defined(_DK_DEBUG_)
			uint64 _nameHash = 0;
			DKString _name;
#endif
			DXGI_FORMAT _format = DXGI_FORMAT_UNKNOWN;
			bool _srv = false;
		};

		Size _size = Size::Window;
		uint32 _width = 0;
		uint32 _height = 0;
		uint32 _colorCount = 0;
		Attachment _colors[D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT];
		Attachment _depth;
	};

	struct RenderPassAttachment
	{
		ITextureRef _texture;
		D3D12_CPU_DESCRIPTOR_HANDLE _view = {};
	};

	struct RenderPassTargets
	{
		RenderResourcePtr<ID3D12DescriptorHeap> _rtvHeap, _dsvHeap;
		RenderPassAttachment _colors[D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT];
		RenderPassAttachment _depth;
		uint32 _colorCount = 0;
		uint32 _width = 0;
		uint32 _height = 0;
	};

	struct RenderTarget
	{
#if defined(_DK_DEBUG_)
		DKString _name;
#endif
		RenderTargetDefinition _definition;
		RenderPassTargets _targets;
	};

	enum class RenderPassLoadAction : uint8 { Load, Clear };
	enum class RenderPassStoreAction : uint8 { Keep, ShaderRead };

	struct RenderPassBinding
	{
		const RenderTarget* _target = nullptr;
		RenderPassLoadAction _load = RenderPassLoadAction::Load;
		RenderPassStoreAction _store = RenderPassStoreAction::Keep;
	};

	struct RenderPass
	{
		struct CreateInfo
		{
			DKVector<DKPair<DKString, Pipeline::CreateInfo>> _pipelineArr;
			RenderPassBinding _binding;
		};

		DKHashMap<uint64, Pipeline> _pipelineMap;
		RenderPassBinding _binding;
#if defined(_DK_DEBUG_)
		uint32 _gpuTimingIndex = UINT32_MAX;
#endif

		dk_inline Pipeline* getPipeline(const char* pipelineName, uint32 permutationIndex = 0)
		{
			DKHashMap<uint64, Pipeline>::iterator iter = _pipelineMap.find(pipelinePermutationHash(pipelineName, permutationIndex));
			DK_ASSERT_LOG(iter != _pipelineMap.end(), "존재하지 않는 Pipeline을 찾습니다.\nPipelineName: %s", pipelineName);
			if (iter == _pipelineMap.end())
				return nullptr;

			return &iter->second;
		}
	};

	struct RenderPassInstance
	{
		RenderPass* _definition = nullptr;
		RenderPassBinding _binding;
#if defined(_DK_DEBUG_)
		uint32 _gpuTimingIndex = UINT32_MAX;
#endif
	};

	extern RenderPass* gCurrentBindedRenderPass;
	extern Pipeline* gCurrentBindedPipeline;

#ifdef _DK_DEBUG_
#define RENDERING_ALREADY_BIND(object, name) \
if(object != nullptr) \
{ \
	DK_ASSERT_LOG(false, "이미 Bind되어 있습니다. Bind를 건너뜁니다. Name: %s", name); \
	break; \
}
#define RENDERING_VERIFY(object, name) \
if (object == nullptr) \
{ \
	DK_ASSERT_LOG(false, "Rendering object was not found"); \
	break; \
}
#else
#define RENDERING_ALREADY_BIND(object, name)
#define RENDERING_VERIFY(object, name)
#endif

#define startRenderPass(renderModule, pass) \
do{ \
	RenderModule& currentRenderModule = renderModule; \
	currentRenderModule.beginRenderPass(pass)

#define endRenderPass() \
	currentRenderModule.finishRenderPass(); \
}while(false)

#if defined(_DK_DEBUG_)
#define GPU_TIMING_SCOPE(renderModule, name) RenderModule::GpuTimingScope gpuTimingScope(renderModule, name)
#else
#define GPU_TIMING_SCOPE(renderModule, name)
#endif

#define startPipeline(pipelineName) startPipelinePermutation(pipelineName, 0)

#define startPipelinePermutation(pipelineName, permutationIndex) \
do{ \
	RENDERING_ALREADY_BIND(gCurrentBindedPipeline, pipelineName); \
	Pipeline* findPipeline = gCurrentBindedRenderPass->getPipeline(pipelineName, permutationIndex); \
	gCurrentBindedPipeline = findPipeline; \
	RENDERING_VERIFY(gCurrentBindedPipeline, pipelineName); \
	if (gCurrentBindedPipeline == nullptr) \
		break; \
	GPU_TIMING_SCOPE(currentRenderModule, pipelinePermutationName(pipelineName, permutationIndex)); \
	currentRenderModule.bindPipeline(*gCurrentBindedPipeline, gCurrentBindedPipeline->_type)

#define endPipeline() \
	gCurrentBindedPipeline = nullptr; \
}while(false)

#define setRootConstantParameter(name, value) \
{ \
	static_assert(sizeof(value) == 4, "Root constant value must be 4 bytes."); \
	const RootConstant32BitParameterBindingInfo* bindingInfo = gCurrentBindedPipeline->getRootConstantParameter(name); \
	RENDERING_VERIFY(bindingInfo, name); \
	currentRenderModule.setRoot32BitConstants(bindingInfo->_rootParameterIndex, 1, &value, bindingInfo->_offset, gCurrentBindedPipeline->_type); \
}

#define setConstantBuffer(name, buffer) \
{ \
	const ShaderParameter* shaderParameter = gCurrentBindedPipeline->getShaderParameter(name); \
	RENDERING_VERIFY(shaderParameter, name); \
	currentRenderModule.bindConstantBuffer(shaderParameter->_rootParameterIndex, buffer, gCurrentBindedPipeline->_type); \
}
#define setShaderResourceView(name, buffer) \
{ \
	const ShaderParameter* shaderParameter = gCurrentBindedPipeline->getShaderParameter(name); \
	RENDERING_VERIFY(shaderParameter, name); \
	currentRenderModule.bindShaderResourceView(shaderParameter->_rootParameterIndex, buffer, gCurrentBindedPipeline->_type); \
}

	class RaytracingRenderer;

	struct IBuffer : public std::enable_shared_from_this<IBuffer>
	{
		friend class RenderModule;

		enum class Type
		{
			BACKBUFFER, DEFAULT, UPLOAD, TEXTURE, COUNT
		};

	public:
		IBuffer() = default;
		IBuffer(IBuffer&& rhs) = default;
		IBuffer([[maybe_unused]] const Type type, RenderResourcePtr<ID3D12Resource>&& buffer, const uint32 bufferSize, const D3D12_RESOURCE_STATES state)
			: _buffer(DK::move(buffer))
			, _bufferSize(bufferSize)
			, _currentState(state)
#if defined(_DK_DEBUG_)
			, _type(type)
#endif
		{}
		IBuffer(RenderResourcePtr<ID3D12Resource>&& buffer, const uint32 width, const uint32 height, const uint32 bitPerPixel, const uint32 mipLevelCount, const D3D12_RESOURCE_STATES state)
			: _buffer(DK::move(buffer))
			, _bufferSize(width* height* bitPerPixel)
			, _currentState(state)
#if defined(_DK_DEBUG_)
			, _type(Type::TEXTURE)
#endif
		{}

		IBuffer& operator=(IBuffer&& rhs) = default;

		//ID3D12Resource* operator->()
		//{
		//	DK_ASSERT_LOG(_type != Type::COUNT && isValid(), "");
		//	return _buffer.get();
		//}
		const ID3D12Resource* operator->() const
		{
			DK_ASSERT_LOG(_type != Type::COUNT && isValid(), "");
			return _buffer.get();
		}

		const bool isValid() const
		{
			return _buffer.get() != nullptr;
		}

		void upload(const void* data);

	private:
		/*const*/ RenderResourcePtr<ID3D12Resource> _buffer = nullptr;
		/*const*/ uint32 _bufferSize = 0;

		D3D12_RESOURCE_STATES _currentState;
#if defined(_DK_DEBUG_)
		Type _type = Type::COUNT;
#endif
	};

	struct RaytracingGeometry
	{
		IBufferRef _vertices, _indices, _material;
		uint32 _vertexCount = 0, _vertexStride = 0, _indexCount = 0, _materialStride = 0;
		float4x4 _world;
	};

	struct RaytracingAccelerationStructure
	{
		IBufferRef _result, _scratch, _instances;
		DKVector<IBufferRef> _bottomLevels, _bottomLevelScratch;
	};

	class ITexture : public std::enable_shared_from_this<ITexture>
	{
		friend class RenderModule;

	public:
		static constexpr TextureResourceViewType kErrorTextureResourceViewIndex = 0xffffffff;

	private:
		ITexture() = default;
		ITexture(const char* debugName, const uint8 mipLevelCount, const DXGI_FORMAT format, IBuffer&& textureBuffer)
			: _mipLevelCount(mipLevelCount)
			, _format(format)
			, _textureBuffer(DK::move(textureBuffer))
		{
#if defined(_DK_DEBUG_)
			_path = debugName;
#endif
		}
		ITexture(const char* debugName, const uint8 mipLevelCount, const DXGI_FORMAT format, IBufferRef&& textureBuffer)
			: ITexture(debugName, mipLevelCount, format, DK::move(*textureBuffer.get()))
		{
			textureBuffer.reset();
		}
		ITexture(ITexture&& rhs) = default;

		ITexture& operator=(ITexture&& rhs) = default;

	public:
		~ITexture();

#if defined(_DK_DEBUG_)
		dk_inline const DKString& getPath() const
		{
			return _path;
		}
#endif
		dk_inline const uint8 getMipLevelCount() const
		{
			return _mipLevelCount;
		}
		dk_inline const DXGI_FORMAT getFormat() const
		{
			return _format;
		}
		dk_inline const IBuffer& getTextureBuffer() const
		{
			return _textureBuffer;
		}
		dk_inline IBuffer& getTextureBuffer()
		{
			return _textureBuffer;
		}
		dk_inline const TextureResourceViewType& getSRV() const noexcept
		{
			DK_ASSERT_LOG(_textureSRVIndex != kErrorTextureResourceViewIndex, "유효하지 않은 TextureSRV입니다. Path: %s", _path.c_str());
			return _textureSRVIndex;
		}
		dk_inline const TextureResourceViewType& getUAV() const noexcept
		{
			DK_ASSERT_LOG(_textureUAVIndex != kErrorTextureResourceViewIndex, "유효하지 않은 TextureSRV입니다. Path: %s", _path.c_str());
			return _textureUAVIndex;
		}

	private:
#if defined(_DK_DEBUG_)
		DKString _path;
#endif
		uint64 _cachePathHash = 0;
		/*const*/ uint8 _mipLevelCount = 1;
		/*const*/ DXGI_FORMAT _format = DXGI_FORMAT_FORCE_UINT;
		/*const*/ IBuffer _textureBuffer;

		TextureResourceViewType _textureSRVIndex = kErrorTextureResourceViewIndex;
		TextureResourceViewType _textureUAVIndex = kErrorTextureResourceViewIndex;
	};


	static constexpr uint32 kFrameCount = 1;
	static constexpr uint32 kBackBufferCount = 2;

	struct DKCommandList
	{
		friend class RenderModule;
		friend void IBuffer::upload(const void* data);

		dk_inline DKCommandList()
		{
		}
		dk_inline DKCommandList(ID3D12CommandAllocator* commandAllocators[kBackBufferCount], ID3D12GraphicsCommandList4* commandList)
			: _commandList(DK::move(commandList))
		{
			for (uint32 i = 0; i < kBackBufferCount; ++i)
				_commandAllocators[i] = DK::move(commandAllocators[i]);
		}

	private:
		ID3D12GraphicsCommandList4* operator->()
		{
			return _commandList.get();
		}
		const ID3D12GraphicsCommandList4* operator->() const
		{
			return _commandList.get();
		}

		operator ID3D12GraphicsCommandList4* ()
		{
			return _commandList.get();
		}

	private:
		RenderResourcePtr<ID3D12CommandAllocator> _commandAllocators[kBackBufferCount];
		RenderResourcePtr<ID3D12GraphicsCommandList4> _commandList;
		uint32 _lastResetIndex = 0;

		struct UploadResourcePendingData
		{
			IBufferRef _target = nullptr;
			DKVector<uint8> _data;
			void* _dataPtr = nullptr;

			const void* getData() const { return _dataPtr == nullptr ? _data.data() : _dataPtr; }
		};
		DKVector<UploadResourcePendingData> _uploadResourcePendingArray;
		DKVector<UploadResourcePendingData> _prevUploadResourcePendingArray;

		struct CopyResourcePendingData
		{
			static constexpr const uint32 INVALID_AFTER_STATE = 0xFFFFFFFF;

			IBufferRef _source;
			IBufferRef _target;
			D3D12_RESOURCE_STATES _afterState = static_cast<D3D12_RESOURCE_STATES>(INVALID_AFTER_STATE);
		};
		DKVector<CopyResourcePendingData> _copyResourcePendingArray;
		DKVector<CopyResourcePendingData> _prevCopyResourcePendingArray;

		struct TextureRegionPendingData
		{
			ITextureRef _target;
			IBufferRef _source;
			D3D12_PLACED_SUBRESOURCE_FOOTPRINT _footprint = {};
			uint32 _x = 0, _y = 0;
		};
		DKVector<TextureRegionPendingData> _textureRegionPendingArray;
		DKVector<TextureRegionPendingData> _prevTextureRegionPendingArray;
	};

	class RenderModule
	{
		friend void IBuffer::upload(const void* data);

	public:
		static uint32 kCurrentFrameIndex;
		static uint32 kCurrentBackBufferIndex;
		static uint32 kWidth;
		static uint32 kHeight;

	public:
		~RenderModule();

		bool initialize(const HWND hwnd, const uint32 width, const uint32 height);
		D3D_SHADER_MODEL getShaderModel() const { return _shaderModel; }

		const bool resize(const uint32 width, const uint32 height);

		void destroy();

		bool createRenderPass(ShaderCompiler& shaderCompiler, const DKString& renderPassName, RenderPass::CreateInfo&& renderPassCreateInfo);
#if defined(_DK_DEBUG_)
		bool reloadShader(DKHashSet<const RenderPass*>& outChangedPasses);
		void ReportLiveObjects() const;

		class GpuTimingScope
		{
		public:
			GpuTimingScope(RenderModule& renderModule, const DKString& name);
			~GpuTimingScope();
			GpuTimingScope(const GpuTimingScope&) = delete;
			GpuTimingScope& operator=(const GpuTimingScope&) = delete;

		private:
			RenderModule& _renderModule;
			size_t _sampleIndex;
		};

		struct GpuTiming
		{
			uint64 _nameHash = 0;
			DKString _name;
			uint32 _parentIndex = UINT32_MAX;
			uint32 _depth = 0;
			DKVector<uint32> _childIndices;
			double _milliseconds = 0.0;
			double _peakMilliseconds = 0.0;
			uint32 _executionCount = 0;
		};

		const DKVector<GpuTiming>& getGpuTimings() const { return _gpuTimings; }
		double getGpuTotalMilliseconds() const { return _gpuTotalMilliseconds; }
		double getGpuTotalPeakMilliseconds() const { return _gpuTotalPeakMilliseconds; }
		bool hasGpuTimings() const { return _hasGpuTimings; }
		void resetGpuTimingPeaks();
#endif

		// SceneRenderer 전용 함수
		void preRender();
		bool createRenderTarget(const DKString& name, RenderTargetDefinition&& definition);
		const RenderTarget* findRenderTarget(const char* name) const;
		void beginRenderPass(RenderPass& pass);
		void beginRenderPass(const RenderPassInstance& instance);
		void finishRenderPass();


		bool bindPipeline(Pipeline& pipeline, const Pipeline::Type type);
		void setRoot32BitConstants(const uint32 rootParameterIndex, const uint32 count, const void* data, uint32 offset, const Pipeline::Type type);
		void bindConstantBuffer(const uint32 rootParameterIndex, const IBufferRef& buffer, const Pipeline::Type type);
		void bindShaderResourceView(const uint32 rootParameterIndex, const IBufferRef& buffer, const Pipeline::Type type);
		void setVertexBuffers(const uint32 startSlot, const uint32 numViews, const D3D12_VERTEX_BUFFER_VIEW* view);
		void setIndexBuffer(const D3D12_INDEX_BUFFER_VIEW* view);
		void drawIndexedInstanced(const uint32 indexCountPerInstance, const uint32 instanceCount, const uint32 startIndexLocation, const int baseVertexLocation, const uint32 startInstanceLocation);
		void dispatch(const uint32 threadGroupCountX, const uint32 threadGroupCountY, const uint32 threadGroupCountZ);
		void dispatchRays(const uint32 width, const uint32 height, const uint32 depth = 1);
		bool supportsRaytracing() const;
		bool buildRaytracingScene(const DKVector<RaytracingGeometry>& geometries, RaytracingAccelerationStructure& result);
		void copyTextureToRenderTarget(ITextureRef& source, ITexture& target);
		void endRender();

		// helper 함수
		IBufferRef createConstantBuffer(const uint32 size, const wchar_t* debugName);
		IBufferRef createUploadBuffer(const uint32 size, const wchar_t* debugName);
		IBufferRef createStructuredBuffer(const void* data, uint32 elementSize, uint32 elementCount, const wchar_t* debugName);
		IBufferRef createVertexBuffer(const void* data, const uint32 strideSize, const uint32 vertexCount, VertexBufferViewRef& outView, const wchar_t* debugName);
		IBufferRef createIndexBuffer(const uint32* data, const uint32 indexCount, IndexBufferViewRef& outView, const wchar_t* debugName);
		ITextureRef createTexture(const char* debugName, const uint32 width, const uint32 height, const byte* data, const DXGI_FORMAT format, const D3D12_RESOURCE_FLAGS flags, const D3D12_RESOURCE_STATES state, const bool createSRV, const bool createUAV);
		ITextureRef createTexture(const char* debugName, const uint32 width, const uint32 height, const D3D12_SUBRESOURCE_DATA* initialData, const uint8 mipLevelCount, const DXGI_FORMAT format, const D3D12_RESOURCE_FLAGS flags, const D3D12_RESOURCE_STATES state, const bool createSRV, const bool createUAV);
		uint64 getAllocationByteCount(ITexture& texture) const;
		double getGpuFrameMilliseconds() const { return _gpuFrameMilliseconds; }
		ITextureRef createTexture3D(const char* debugName, const uint32 width, const uint32 height, const uint32 depth, const DXGI_FORMAT format, const D3D12_RESOURCE_FLAGS flags, const D3D12_RESOURCE_STATES state, const bool createSRV, const bool createUAV);
		ITextureRef loadAndCreateTexture(const DKString& path);
		bool queueTextureRegion(const ITextureRef& texture, uint32 x, uint32 y, uint32 width, uint32 height, const void* data, uint32 rowPitch);
		void deleteTexture(ITexture* texture);
		void deallocateTextureSRV(const TextureResourceViewType index);
		void deallocateTextureUAV(const TextureResourceViewType index);
		void copyResource(const IBufferRef& targetBuffer, const IBufferRef& sourceBuffer, const D3D12_RESOURCE_STATES afterState);

		void resourceBarrierTransition(ITextureRef& texture, const D3D12_RESOURCE_STATES afterState);
		void resourceBarrierTransition(IBuffer& buffer, const D3D12_RESOURCE_STATES afterState);

		RenderPass* findRenderPass(const char* name);
		const RenderPassInstance* findRenderPassInstance(const char* name) const;
		bool createRenderPassInstance(const DKString& name, const DKString& definitionName, const RenderPassBinding& binding);
		void waitAllGPU();

	private:
		bool initialize_createDeviceAndCommandQueueAndSwapChain(const HWND hwnd, const uint32 width, const uint32 height);
		const bool createCommandList(DKCommandList& outCommandList);
		bool initialize_createFence();
		bool createBackBufferTargets(uint32 width, uint32 height);
		bool createRenderPassTargets(const char* debugName, const RenderTargetDefinition& definition,
			uint32 width, uint32 height, RenderPassTargets& targets);
		void beginRenderPass(RenderPass& pass, const RenderPassBinding& binding);
		void bindRenderPassTargets(const RenderPassTargets& targets, RenderPassLoadAction load, DXGI_FORMAT depthFormat);
		bool createRootSignature(const Pipeline::CreateInfo& createInfo, const DKVector<ShaderResourceReflection>& resources, Pipeline& inoutPipeline);
		bool createPipelineObjectState(ShaderCompiler& shaderCompiler, const Pipeline::CreateInfo& pipelineCreateInfo, Pipeline& inoutPipeline, const Pipeline* previous = nullptr);
		bool createShaderBindingTable(const Pipeline::CreateInfo& createInfo, RaytracingPipelineData& pipeline);

		const bool allocateTextureSRV(ITexture& texture);
		const bool allocateTextureUAV(ITexture& texture);

		IBufferRef createTextureBuffer(const D3D12_RESOURCE_DESC& desc, const D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE* clearValue, const wchar_t* debugName);
		IBufferRef createBuffer2DInternal(const uint32 width, const uint32 height, const uint32 mipLevelCount, const DXGI_FORMAT format, const D3D12_RESOURCE_FLAGS flags, const D3D12_HEAP_TYPE type, const D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE* clearValue, const wchar_t* debugName);
		IBufferRef createDefaultBuffer(const void* data, const uint32 bufferSize, const D3D12_RESOURCE_STATES state, const wchar_t* debugName);
		IBufferRef createAccelerationBuffer(const uint64 size, const D3D12_RESOURCE_STATES state);

		void execute(const bool present = false);

		void resourceBarrierTransition(IBufferRef& buffer, const D3D12_RESOURCE_STATES afterState);

		void waitFenceAndResetCommandList();
		void waitForFence(uint32 frameIndex);
		void resetCommandList();
		void resolveTimestampQueries(ID3D12QueryHeap* queryHeap, uint32 queryCount, ID3D12Resource* readback);
		void readGpuFrameTiming();
#if defined(_DK_DEBUG_)
		void reportGpuAssert();
		uint32 registerGpuTiming(const DKString& name, uint32 parentIndex = UINT32_MAX);
		void beginGpuTiming(uint32 timingIndex);
		void finishGpuTiming();
		void resolveGpuTimings();
		void readGpuTimings();
#endif

#if defined(_DK_DEBUG_)
	public:
		bool _isDestroyed = false;
#endif

	private:
#if defined(_DK_DEBUG_)
		struct GpuTimestampBlock
		{
			RenderResourcePtr<ID3D12QueryHeap> _queryHeap;
			RenderResourcePtr<ID3D12Resource> _readback;
		};

		static constexpr uint32 GPU_TIMINGS_PER_BLOCK = 64;
		DKVector<GpuTimestampBlock> _gpuTimestampBlocks;
		DKVector<GpuTiming> _gpuTimings;
		DKVector<size_t> _gpuTimingScopeStack;
		DKVector<uint32> _recordedGpuTimingSamples;
		DKVector<uint32> _submittedGpuTimingSamples;
		double _gpuTotalMilliseconds = 0.0;
		double _gpuTotalPeakMilliseconds = 0.0;
		bool _gpuTimingsPending = false;
		bool _hasGpuTimings = false;

		//GPU Assert
		IBufferRef _gpuAssertBuffer;
		IBufferRef _gpuAssertResetUpload;
		RenderResourcePtr<ID3D12Resource> _gpuAssertReadback;
		bool _gpuAssertReadbackPending = false;
#endif

		// resource
        bool _useWarpDevice = false;
		RenderResourcePtr<ID3D12Device8> _device = nullptr;
		D3D_SHADER_MODEL _shaderModel = D3D_SHADER_MODEL_6_0;
		RenderResourcePtr<ID3D12CommandQueue> _commandQueue;
		DKCommandList _commandList;
		uint64 _fenceValues[kFrameCount] = {};
		bool _frameSubmitted = false;
		RenderResourcePtr<ID3D12Fence> _fences[kFrameCount];
		HANDLE _fenceEvent = nullptr;
		RenderResourcePtr<IDXGISwapChain4> _swapChain = nullptr;
		// Release에서도 측정하는 프레임 전체 GPU 시간
		uint64 _gpuTimestampFrequency = 0;
		RenderResourcePtr<ID3D12QueryHeap> _gpuFrameQueryHeap;
		RenderResourcePtr<ID3D12Resource> _gpuFrameReadback;
		bool _gpuFrameTimingPending = false;
		double _gpuFrameMilliseconds = -1.0;	// 최근 값의 지수 이동 평균. 측정 전에는 음수다.

		uint32 _renderTargetViewSize = 0;
		uint32 _bindlessViewSize = 0;

		RenderResourcePtr<ID3D12DescriptorHeap> _backBufferRtvHeap;
#if defined(USE_IMGUI)
		RenderResourcePtr<ID3D12DescriptorHeap> _imguiDescriptorHeap;
		static constexpr uint32 kImGuiDescriptorCount = 64;
		bool _imguiDescriptorUsed[kImGuiDescriptorCount] = {};
#endif

		// RenderTarget + BackBuffer
		DKHashMap<uint64, RenderTarget> _renderTargets;
		RenderPassTargets _backBufferPassTargets[kBackBufferCount];
		const RenderPassTargets* _passTargetsToTransition = nullptr;

		// Texture
		static constexpr const uint32 kMaxTextureSRVCount = 1024;
		static constexpr const uint32 kMaxTextureUAVCount = 1024;
		uint32 _currentTextureSRV = 0;
		uint32 _currentTextureUAV = 0;
		DKVector<TextureResourceViewType> _deletedTextureSRVArr;
		DKVector<TextureResourceViewType> _deletedTextureUAVArr;
		DKHashMap<uint64, ITexture*> _textureContainer;
		RenderResourcePtr<ID3D12DescriptorHeap> _textureDescriptorHeap;

		DKHashMap<uint64, RenderPass> _renderPassMap;
		DKHashMap<uint64, RenderPassInstance> _renderPassInstances;

#if defined(_DK_DEBUG_)
	public:
		bool _blockUpload = false;
		bool _blockCopy = false;
#endif
	};
}
