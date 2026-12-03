#include "stdafx.h"
#include "ShaderCompiler.h"
#include "RenderModule.h"
#include "FileUtil.h"
#if defined(_DK_DEBUG_)
#include "GpuAssertDiagnostics.h"
#endif

#include <d3d12shader.h>

namespace DK
{
	template<typename Reflection>
	static bool collectResources(Reflection* reflection, uint32 resourceCount, DKVector<ShaderResourceReflection>& outResources)
	{
		for (uint32 i = 0; i < resourceCount; ++i)
		{
			D3D12_SHADER_INPUT_BIND_DESC desc{};
			if (FAILED(reflection->GetResourceBindingDesc(i, &desc)))
			{
				DK_ASSERT_LOG(false, "Shader Reflection 실패");
				return false;
			}

			ShaderResourceReflection resource;
			resource._nameHash = StringUtil::registerHash(desc.Name);
#if defined(_DK_DEBUG_)
			resource._name = desc.Name;
#endif
			resource._type = desc.Type;
			resource._dimension = desc.Dimension;
			resource._register = desc.BindPoint;
			resource._space = desc.Space;
			resource._bindCount = desc.BindCount;

			bool isDuplicate = false;
			for (const ShaderResourceReflection& prevReflection : outResources)
			{
				if (prevReflection._nameHash == resource._nameHash)
				{
					if (prevReflection._type != resource._type || prevReflection._dimension != resource._dimension ||
						prevReflection._register != resource._register || prevReflection._space != resource._space ||
						prevReflection._bindCount != resource._bindCount)
					{
						DK_LOG("Shader stages use different bindings for %s.", desc.Name);
						return false;
					}
					isDuplicate = true;
					break;
				}
			}
			if (isDuplicate)
				continue;

			if (desc.Type == D3D_SIT_CBUFFER)
			{
				ID3D12ShaderReflectionConstantBuffer* cb = reflection->GetConstantBufferByName(desc.Name);
				D3D12_SHADER_BUFFER_DESC cbDesc{};
				if (cb == nullptr || FAILED(cb->GetDesc(&cbDesc)))
				{
					DK_ASSERT_LOG(false, "Shader Reflection 실패");
					return false;
				}

				resource._constantBufferSize = cbDesc.Size;

				for (uint32 j = 0; j < cbDesc.Variables; ++j)
				{
					ID3D12ShaderReflectionVariable* variable = cb->GetVariableByIndex(j);

					D3D12_SHADER_VARIABLE_DESC variableDesc{};
					if (variable == nullptr || FAILED(variable->GetDesc(&variableDesc)))
					{
						DK_ASSERT_LOG(false, "Shader Reflection 실패");
						return false;
					}

					ShaderVariableReflection value;
					value._nameHash = StringUtil::registerHash(variableDesc.Name);
#if defined(_DK_DEBUG_)
					value._name = variableDesc.Name;
#endif
					value._offset = variableDesc.StartOffset;
					value._size = variableDesc.Size;

					resource._variables.push_back(DK::move(value));
				}
			}

			outResources.push_back(DK::move(resource));
		}

		return true;
	}

	static constexpr uint64 kShaderHashSeed = StringUtil::hash("DuckingEngine shader cache v1");

	static uint64 hashBytes(const void* data, size_t size, uint64 hash)
	{
		const uint8* bytes = static_cast<const uint8*>(data);
		for (size_t i = 0; i < size; ++i)
			hash = (hash ^ bytes[i]) * 1099511628211ull;
		return hash;
	}

	struct ShaderCacheHeader
	{
		uint64 _sourceHash;
		uint64 _artifactHash;
		uint32 _dxilSize;
		uint32 _reflectionSize;
	};
	static_assert(sizeof(ShaderCacheHeader) == 24 && offsetof(ShaderCacheHeader, _artifactHash) == 8 && offsetof(ShaderCacheHeader, _dxilSize) == 16 && offsetof(ShaderCacheHeader, _reflectionSize) == 20);

	static uint64 hashShaderArtifacts(IDxcBlob* dxil, IDxcBlob* reflection)
	{
		const size_t dxilSize = dxil->GetBufferSize();
		const uint64 dxilHash = hashBytes(dxil->GetBufferPointer(), dxilSize, hashBytes(&dxilSize, sizeof(dxilSize), kShaderHashSeed));
		return hashBytes(reflection->GetBufferPointer(), reflection->GetBufferSize(), dxilHash);
	}

	bool ShaderCompiler::readCache(const DKString& path, uint64 sourceHash, CompiledShader& shader)
	{
		if (FileUtil::exist(path) == false)
			return false;

		FileReader reader(path);
		ShaderCacheHeader header{};
		if (reader.size() < sizeof(header) || reader.read(&header, sizeof(header)) == false || header._sourceHash != sourceHash ||
			header._dxilSize == 0 || header._reflectionSize == 0 || reader.size() != sizeof(header) + uint64(header._dxilSize) + header._reflectionSize)
			return false;

		DKVector<uint8> data(size_t(header._dxilSize) + header._reflectionSize);
		if (reader.read(data.data(), data.size()) == false)
			return false;

		IDxcBlobEncoding* dxil = nullptr;
		if (FAILED(_utils->CreateBlob(data.data(), header._dxilSize, DXC_CP_ACP, &dxil)))
			return false;
		shader._dxil = dxil;

		IDxcBlobEncoding* reflection = nullptr;
		if (FAILED(_utils->CreateBlob(data.data() + header._dxilSize, header._reflectionSize, DXC_CP_ACP, &reflection)))
			return false;
		shader._reflection = reflection;
		shader._hash = hashShaderArtifacts(dxil, reflection);
		return shader._hash == header._artifactHash;
	}

	void ShaderCompiler::writeCache(const DKString& path, uint64 sourceHash, CompiledShader& shader) const
	{
		const size_t dxilSize = shader._dxil->GetBufferSize();
		const size_t reflectionSize = shader._reflection->GetBufferSize();
		if (dxilSize > UINT32_MAX || reflectionSize > UINT32_MAX)
			return;

		const ShaderCacheHeader header{ sourceHash, shader._hash, static_cast<uint32>(dxilSize), static_cast<uint32>(reflectionSize) };
		// 같은 캐시를 쓰는 엔진 프로세스의 임시 파일을 분리한다.
		const DKString temporaryPath = path + "." + StringUtil::toString(static_cast<uint32>(GetCurrentProcessId())) + ".tmp";
		FileWriter writer;
		const bool written = writer.open(temporaryPath) && writer.write(&header, sizeof(header)) && writer.write(shader._dxil->GetBufferPointer(), dxilSize) && writer.write(shader._reflection->GetBufferPointer(), reflectionSize);
		const bool closed = writer.close();
		if (written && closed && FileUtil::rename(temporaryPath, path, true))
			return;
		FileUtil::remove(temporaryPath);
	}

	static bool preprocessShader(IDxcCompiler3* compiler, const DxcBuffer& input, const DKVector<LPCWSTR>& arguments, IDxcIncludeHandler* includes, const char* shaderPath, DKString& output)
	{
		DKVector<LPCWSTR> preprocessArguments = arguments;
		preprocessArguments.push_back(L"-P");	// #include와 매크로를 펼치는 전처리까지만 진행. 따라서 아래 Compile은 매우 짧게 끝남
		IDxcResult* rawResult = nullptr;
		const HRESULT hr = compiler->Compile(&input, preprocessArguments.data(), static_cast<uint32>(preprocessArguments.size()), includes, IID_PPV_ARGS(&rawResult));
		RenderResourcePtr<IDxcResult> result = rawResult;
		HRESULT status = E_FAIL;
		if (FAILED(hr) || result.get() == nullptr || FAILED(result->GetStatus(&status)) || FAILED(status))
		{
			if (result.get() != nullptr)
			{
				IDxcBlobUtf8* rawErrors = nullptr;
				result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&rawErrors), nullptr);
				RenderResourcePtr<IDxcBlobUtf8> errors = rawErrors;
				DK_LOG("Shader preprocessing failed: %s\n%s", shaderPath, errors.get() != nullptr ? errors->GetStringPointer() : "");
			}
			return false;
		}

		IDxcBlobUtf8* rawText = nullptr;
		const HRESULT textResult = result->GetOutput(DXC_OUT_HLSL, IID_PPV_ARGS(&rawText), nullptr);
		RenderResourcePtr<IDxcBlobUtf8> text = rawText;
		if (FAILED(textResult) || text.get() == nullptr)
			return false;

		output.assign(text->GetStringPointer(), text->GetStringLength());
		return true;
	}

#if defined(_DK_DEBUG_)
	// DXC가 include를 확장한 뒤 파일 경로를 캐시와 리로드에서 동일하게 쓰는 ID로 바꾼다.
	static bool resolveGpuAssertFileIds(DKString& output)
	{
		const DKString marker = "GpuAssertFileId(";
		size_t start = 0;
		while ((start = output.find(marker, start)) != DKString::npos)
		{
			size_t cursor = start + marker.size();
			while (cursor < output.size() && StringUtil::isWhitespace(output[cursor]))
				++cursor;
			if (cursor == output.size() || output[cursor++] != '"')
				return false;
			DKString filename;
			bool closed = false;
			while (cursor < output.size())
			{
				char c = output[cursor++];
				if (c == '"')
				{
					closed = true;
					break;
				}
				if (c == '\\' && cursor < output.size())
					c = output[cursor++];
				filename += c;
			}
			while (cursor < output.size() && StringUtil::isWhitespace(output[cursor]))
				++cursor;
			if (closed == false || cursor == output.size() || output[cursor++] != ')')
				return false;
			const uint32 fileId = registerGpuAssertFile(filename);
			if (fileId == 0)
				return false;
			const DKString id = StringUtil::toString(fileId) + "u";
			output.replace(start, cursor - start, id);
			start += id.size();
		}
		return true;
	}

	uint64 ShaderCompiler::hashBindingLayout(const DKVector<ShaderResourceReflection>& resources)
	{
		uint64 bindingsHash = kShaderHashSeed;
		for (const ShaderResourceReflection& resource : resources)
		{
			// GPUASSERT UAV는 렌더러가 자동으로 바인딩한다.
			if (resource._nameHash == StringUtil::hash("GpuAssertBuffer"))
				continue;

			const uint32 binding[] = {
				static_cast<uint32>(resource._type), static_cast<uint32>(resource._dimension),
				resource._bindCount, resource._constantBufferSize
			};
			uint64 resourceHash = hashBytes(binding, sizeof(binding), resource._nameHash);
			// 단일 루트 바인딩은 이름으로 찾아 연결하고, 고정 테이블과 샘플러는 슬롯을 유지한다.
			const bool usesRootBinding = resource._bindCount == 1 && (resource._type == D3D_SIT_CBUFFER || resource._type == D3D_SIT_STRUCTURED || resource._type == D3D_SIT_RTACCELERATIONSTRUCTURE || resource._type == D3D_SIT_UAV_RWBYTEADDRESS);
			if (usesRootBinding == false)
			{
				const uint32 slot[] = { resource._register, resource._space };
				resourceHash = hashBytes(slot, sizeof(slot), resourceHash);
			}
			for (const ShaderVariableReflection& variable : resource._variables)
			{
				const uint32 layout[] = { variable._offset, variable._size };
				resourceHash ^= hashBytes(layout, sizeof(layout), variable._nameHash);
			}
			bindingsHash ^= resourceHash;
		}
		return bindingsHash;
	}
#endif
	ShaderCompiler::ShaderCompiler(const D3D_SHADER_MODEL shaderModel)
		: _shaderModel(shaderModel)
	{
		IDxcUtils* utils;
		HRESULT hr = DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&utils));
		if (FAILED(hr) == true)
		{
			DK_ASSERT_LOG(false, "");
			return;
		}
		_utils = utils;

		IDxcCompiler3* compiler;
		hr = DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler));
		if (FAILED(hr))
		{
			DK_ASSERT_LOG(false, "");
			return;
		}
		_compiler3 = compiler;

		IDxcVersionInfo2* rawVersion = nullptr;
		if (SUCCEEDED(_compiler3->QueryInterface(IID_PPV_ARGS(&rawVersion))))
		{
			RenderResourcePtr<IDxcVersionInfo2> version = rawVersion;
			uint32 major = 0, minor = 0, flags = 0, commitCount = 0;
			char* commitHash = nullptr;
			if (SUCCEEDED(version->GetVersion(&major, &minor)) && SUCCEEDED(version->GetFlags(&flags)) && SUCCEEDED(version->GetCommitInfo(&commitCount, &commitHash)) && commitHash != nullptr)
			{
				const uint32 versionNumbers[] = { major, minor, flags, commitCount };
				_compilerHash = StringUtil::hash(commitHash, hashBytes(versionNumbers, sizeof(versionNumbers), kShaderHashSeed));
				_cacheDirectory = GlobalPath::makeResourceFullPath(".shader-cache").c_str();
				if (FileUtil::createDirectory(_cacheDirectory) == false)
					_cacheDirectory.clear();
				DK_LOG("DXC Version: %u.%u (%s)", major, minor, commitHash);
			}
			CoTaskMemFree(commitHash);
		}

		_initialized = true;
	}
	bool ShaderCompiler::loadShader(const char* shaderPath, const char* entry, ShaderType shaderType, const DKVector<DKString>& defines, RenderResourcePtr<IDxcBlob>& outShader, D3D12_SHADER_BYTECODE& outBytecode, DKVector<ShaderResourceReflection>& outResources, uint64& outShaderHash, uint32* outThreadGroupSize)
	{
		if (_initialized == false)
			return false;

		const ScopeString<DK_MAX_PATH> shaderFullPath = GlobalPath::makeResourceFullPath(shaderPath);
		const DKStringW shaderPathW = StringUtil::convertCtoWC(shaderFullPath.c_str());
		const DKStringW shaderEntryW = StringUtil::convertCtoWC(entry);

		// 참고: https://simoncoenen.com/blog/programming/graphics/DxcCompiling
		DKVector<LPCWSTR> arguments;
		//-E for the entry point (eg. PSMain)
		// Raytracing의 경우 entry를 쓰지 않음
		if (shaderType != ShaderType::Raytracing)
		{
			arguments.push_back(L"-E");
			arguments.push_back(shaderEntryW.c_str());
		}
		else
		{
			DKString temp(entry);
			DK_ASSERT_LOG(temp.empty(), "Raytracing의 경우 entry를 CompileShader에 지정하지 않습니다.");
		}

		//-T for the target profile (eg. ps_6_2)
		DKStringW targetProfile;
		arguments.push_back(L"-T");
		switch (shaderType)
		{
		case ShaderType::VertexShader:
			targetProfile = L"vs_";
			break;
		case ShaderType::PixelShader:
			targetProfile = L"ps_";
			break;
		case ShaderType::ComputeShader:
			targetProfile = L"cs_";
			break;
		case ShaderType::Raytracing:
			targetProfile = L"lib_";
			//arguments.push_back(L"-HV");
			//arguments.push_back(L"2021");	// HLSL 2021로 컴파일 하란 뜻
			break;
		default:
			DK_ASSERT_LOG(false, "지원하지 않는 ShaderType입니다.");
			return false;
		}
		targetProfile += StringUtil::toWideString(static_cast<uint32>(_shaderModel) >> 4);
		targetProfile += L"_";
		targetProfile += StringUtil::toWideString(static_cast<uint32>(_shaderModel) & 0xf);
		arguments.push_back(targetProfile.c_str());
		// Preserve legacy payload semantics; SM 6.7+ enables access qualifiers by default.
		if (shaderType == ShaderType::Raytracing && _shaderModel >= D3D_SHADER_MODEL_6_7)
			arguments.push_back(L"-disable-payload-qualifiers");

#ifndef _DK_DEBUG_
		// HLSL Object파일에 Reflect, PBD파일을 제거하는 옵션
		// 하지만 IDxcResult에는 여전히 포함하기 때문에 getOutput으로 결과를 가져올 수 있습니다. (DXC_OUT_REFLECTION, DXC_OUT_PDB)
		//Strip reflection data and pdbs (see later)
		arguments.push_back(L"-Qstrip_debug");
		//arguments.push_back(L"-Qstrip_reflect");
#endif

#ifdef _DK_DEBUG_
		arguments.push_back(DXC_ARG_WARNINGS_ARE_ERRORS); //-WX
		arguments.push_back(DXC_ARG_DEBUG); //-Zi
#endif
		arguments.push_back(DXC_ARG_PACK_MATRIX_ROW_MAJOR); //-Zp

		arguments.push_back(L"-I");
		ScopeStringW<DK_MAX_PATH> includePath = GlobalPath::makeResourceFullPathW(L"Material");
		arguments.push_back(includePath.c_str());

		// Own the strings until Compile returns; arguments contains their pointers.
		DKVector<DKStringW> wideDefines;
		wideDefines.reserve(defines.size());
		for (const DKString& define : defines)
			wideDefines.push_back(StringUtil::convertCtoWC(define.c_str()));
		for (const DKStringW& define : wideDefines)
		{
			arguments.push_back(L"-D");
			arguments.push_back(define.c_str());
		}

		const uint64 compilerHash = _compilerHash != 0 ? _compilerHash : kShaderHashSeed;
		uint64 shaderKey = hashBytes(shaderPathW.c_str(), (shaderPathW.size() + 1) * sizeof(wchar_t), compilerHash);
		for (const wchar_t* argument : arguments)
			shaderKey = hashBytes(argument, (StringUtil::strlen(argument) + 1) * sizeof(wchar_t), shaderKey);

		IDxcBlobEncoding* blob = nullptr;
		HRESULT hr = _utils->LoadFile(shaderPathW.c_str(), nullptr, &blob);
		if (FAILED(hr) == true)
		{
			DK_LOG("Cannot load shader source: %s", shaderPath);
			return false;
		}
		RenderResourcePtr<IDxcBlobEncoding> sourceBlob = blob;
		// Keep BOM detection, but treat BOM-less HLSL as UTF-8 instead of CP_ACP.
		BOOL encodingKnown = FALSE;
		UINT32 sourceCodePage = DXC_CP_ACP;
		hr = sourceBlob->GetEncoding(&encodingKnown, &sourceCodePage);
		if (FAILED(hr))
			return false;
		if (encodingKnown == FALSE || sourceCodePage == DXC_CP_ACP)
		{
			IDxcBlobEncoding* utf8Blob = nullptr;
			hr = _utils->CreateBlob(sourceBlob->GetBufferPointer(), static_cast<UINT32>(sourceBlob->GetBufferSize()), DXC_CP_UTF8, &utf8Blob);
			if (FAILED(hr))
			{
				DK_ASSERT_LOG(false, "UTF-8 source creation failed\nPath: %s\nHRESULT: 0x%08X", shaderPath, static_cast<unsigned int>(hr));
				return false;
			}
			sourceBlob = utf8Blob;
		}
		IDxcBlobUtf8* rawSource = nullptr;
		if (FAILED(_utils->GetBlobAsUtf8(sourceBlob.get(), &rawSource)))
			return false;
		RenderResourcePtr<IDxcBlobUtf8> source = rawSource;
#if defined(_DK_DEBUG_)
		DKString sourcePath = FileUtil::fromWidePath(shaderPathW);
		normalizeGpuAssertPath(sourcePath);
		DKString inputText = "#define DK_GPU_ASSERT_ENABLED 1\n#line 1 \"" + sourcePath + "\"\n";
		inputText.append(source->GetStringPointer(), source->GetStringLength());
#else
		const DKString inputText(source->GetStringPointer(), source->GetStringLength());
#endif
		const DxcBuffer input{ inputText.data(), inputText.size(), DXC_CP_UTF8 };

		IDxcIncludeHandler* rawIncludes = nullptr;
		if (FAILED(_utils->CreateDefaultIncludeHandler(&rawIncludes)))
			return false;
		RenderResourcePtr<IDxcIncludeHandler> includes = rawIncludes;
		DKString preprocessedSource;
		if (preprocessShader(_compiler3.get(), input, arguments, includes.get(), shaderPath, preprocessedSource) == false)
			return false;
#if defined(_DK_DEBUG_)
		if (resolveGpuAssertFileIds(preprocessedSource) == false)
			return false;
#endif

		// 캐시 위치가 같아도 소스와 include를 다시 읽어서 변경을 검출한다.
		const uint64 sourceHash = hashBytes(preprocessedSource.data(), preprocessedSource.size(), shaderKey);
		DKString cachePath;
		if (_cacheDirectory.empty() == false)
		{
			DKString fileName;
			if (StringUtil::format(fileName, "%016llx", static_cast<unsigned long long>(shaderKey)))
				cachePath = FileUtil::jointPath(_cacheDirectory, fileName);
		}

		CompiledShader compiled;
		if (cachePath.empty() || readCache(cachePath, sourceHash, compiled) == false)
		{
			const DxcBuffer sourceBuffer{ preprocessedSource.data(), preprocessedSource.size(), DXC_CP_UTF8 };
			IDxcResult* rawResult = nullptr;
			const HRESULT compileResult = _compiler3->Compile(&sourceBuffer, arguments.data(), static_cast<uint32>(arguments.size()), includes.get(), IID_PPV_ARGS(&rawResult));
			RenderResourcePtr<IDxcResult> result = rawResult;
			HRESULT status = E_FAIL;
			if (FAILED(compileResult) || result.get() == nullptr || FAILED(result->GetStatus(&status)) || FAILED(status))
			{
				if (result.get() != nullptr)
				{
					IDxcBlobUtf8* rawErrors = nullptr;
					result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&rawErrors), nullptr);
					RenderResourcePtr<IDxcBlobUtf8> errors = rawErrors;
					DK_LOG("Shader compile failed: %s\n%s", shaderPath, errors.get() != nullptr ? errors->GetStringPointer() : "");
				}
				return false;
			}

			IDxcBlob* dxil = nullptr;
			if (FAILED(result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&dxil), nullptr)) || dxil == nullptr)
				return false;
			compiled._dxil = dxil;
			IDxcBlob* reflection = nullptr;
			if (FAILED(result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflection), nullptr)) || reflection == nullptr)
				return false;
			compiled._reflection = reflection;
			compiled._hash = hashShaderArtifacts(dxil, reflection);
			if (cachePath.empty() == false)
				writeCache(cachePath, sourceHash, compiled);
			DK_LOG("Shader compiled: %s %s", shaderPath, entry);
		}
		else
			DK_LOG("Shader cache hit: %s %s", shaderPath, entry);

		if (readReflection(shaderPath, shaderType, compiled, outResources, outThreadGroupSize) == false)
			return false;

		outShader = DK::move(compiled._dxil);
		outBytecode = { outShader->GetBufferPointer(), outShader->GetBufferSize() };
		outShaderHash = compiled._hash;
		return true;
	}

	bool ShaderCompiler::readReflection(const char* shaderPath, ShaderType shaderType, CompiledShader& shader, DKVector<ShaderResourceReflection>& outResources, uint32* outThreadGroupSize)
	{
		const DxcBuffer reflectionBuffer{ shader._reflection->GetBufferPointer(), shader._reflection->GetBufferSize(), 0 };
		if (shaderType == ShaderType::Raytracing)
		{
			ID3D12LibraryReflection* reflectionPtr;
			const HRESULT hr = _utils->CreateReflection(&reflectionBuffer, IID_PPV_ARGS(&reflectionPtr));
			if (FAILED(hr))
				return false;
			RenderResourcePtr<ID3D12LibraryReflection> reflection = reflectionPtr;

			D3D12_LIBRARY_DESC libraryDesc{};
			if (FAILED(reflection->GetDesc(&libraryDesc)))
				return false;

			for (uint32 i = 0; i < libraryDesc.FunctionCount; ++i)
			{
				ID3D12FunctionReflection* function = reflection->GetFunctionByIndex(i);
				D3D12_FUNCTION_DESC functionDesc{};
				if (function == nullptr || FAILED(function->GetDesc(&functionDesc)))
				{
					DK_ASSERT_LOG(false, "Shader Reflection 실패");
					return false;
				}

				if (collectResources(function, functionDesc.BoundResources, outResources) == false)
					return false;
			}
		}
		else
		{
			ID3D12ShaderReflection* reflectionPtr;
			const HRESULT hr = _utils->CreateReflection(&reflectionBuffer, IID_PPV_ARGS(&reflectionPtr));
			if (FAILED(hr))
			{
				DK_ASSERT_LOG(false, "Shader Reflection 실패");
				return false;
			}
			RenderResourcePtr<ID3D12ShaderReflection> reflection = reflectionPtr;

			D3D12_SHADER_DESC shaderDesc{};
			if (FAILED(reflection->GetDesc(&shaderDesc)))
			{
				DK_ASSERT_LOG(false, "Shader Reflection 실패");
				return false;
			}

			if (shaderType == ShaderType::ComputeShader)
			{
				uint32 sizeX = 0;
				uint32 sizeY = 0;
				uint32 sizeZ = 0;

				reflection->GetThreadGroupSize(&sizeX, &sizeY, &sizeZ);

				if (sizeX == 0 || sizeY == 0 || sizeZ == 0)
				{
					DK_ASSERT_LOG(false, "Compute thread group size is invalid: %s", shaderPath);
					return false;
				}

				if (outThreadGroupSize != nullptr)
				{
					outThreadGroupSize[0] = sizeX;
					outThreadGroupSize[1] = sizeY;
					outThreadGroupSize[2] = sizeZ;
				}
			}

			if (collectResources(reflection.get(), shaderDesc.BoundResources, outResources) == false)
				return false;
		}

		return true;
	}
}
