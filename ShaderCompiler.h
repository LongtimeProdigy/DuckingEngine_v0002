#pragma once

struct IDxcBlob;
struct IDxcUtils;
struct IDxcCompiler3;

enum _D3D_SHADER_INPUT_TYPE : int;
enum _D3D_SRV_DIMENSION : int;
enum D3D_SHADER_MODEL;

namespace DK
{
	struct ShaderVariableReflection
	{
		uint64 _nameHash = 0;
#if defined(_DK_DEBUG_)
		DKString _name;
#endif
		uint32 _offset = 0; // byte 단위
		uint32 _size = 0;   // byte 단위
	};

	struct ShaderResourceReflection
	{
		uint64 _nameHash = 0;
#if defined(_DK_DEBUG_)
		DKString _name;
#endif

		D3D_SHADER_INPUT_TYPE _type{};
		D3D_SRV_DIMENSION _dimension{};

		uint32 _register = 0;
		uint32 _space = 0;
		uint32 _bindCount = 0;

		uint32 _constantBufferSize = 0;
		DKVector<ShaderVariableReflection> _variables;
	};

	enum class ShaderType : uint8
	{
		VertexShader,
		PixelShader,
		ComputeShader,
		Raytracing, 
		COUNT
	};

	class ShaderCompiler
	{
	public:
		explicit ShaderCompiler(const D3D_SHADER_MODEL shaderModel);

		bool loadShader(const char* shaderPath, const char* entry, ShaderType shaderType, const DKVector<DKString>& defines, RenderResourcePtr<IDxcBlob>& outShader, D3D12_SHADER_BYTECODE& outBytecode, DKVector<ShaderResourceReflection>& outResources, uint64& outShaderHash, uint32* outThreadGroupSize = nullptr);
#if defined(_DK_DEBUG_)
		static uint64 hashBindingLayout(const DKVector<ShaderResourceReflection>& resources);
#endif

	private:
		struct CompiledShader
		{
			RenderResourcePtr<IDxcBlob> _dxil;
			RenderResourcePtr<IDxcBlob> _reflection;
			uint64 _hash = 0;
		};

		bool readCache(const DKString& path, uint64 sourceHash, CompiledShader& shader);
		void writeCache(const DKString& path, uint64 sourceHash, CompiledShader& shader) const;
		bool readReflection(const char* shaderPath, ShaderType shaderType, CompiledShader& shader, DKVector<ShaderResourceReflection>& outResources, uint32* outThreadGroupSize);

		bool _initialized = false;
		D3D_SHADER_MODEL _shaderModel;
		RenderResourcePtr<IDxcUtils> _utils = nullptr;
		RenderResourcePtr<IDxcCompiler3> _compiler3 = nullptr;
		DKString _cacheDirectory;
		uint64 _compilerHash = 0;
	};
}
