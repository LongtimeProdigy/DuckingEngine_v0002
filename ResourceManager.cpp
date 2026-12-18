#include "stdafx.h"
#include "ResourceManager.h"

#include "RenderModule.h"

#include "DuckingEngine.h"

#include "Material.h"
#include "Model.h"
#include "Skeleton.h"
#include "Animation.h"
#include "ModelProperty.h"
#include "FileUtil.h"
#include "Resource/Material/ShaderStructures.h"

namespace DK
{
	static bool checkResourcePathEmpty(const DKString& resourcePath)
	{
		if (resourcePath.empty() == false)
			return false;

		DK_ASSERT_LOG(false, "ResourcePath가 비어있습니다. ResourceLoading에 실패합니다.");
		return true;
	}

	static bool readEffectValue(const TiXmlElement& node, const char* name, float& value)
	{
		const char* text = node.Attribute(name);
		return text != nullptr && StringUtil::parseFloat(text, value);
	}

	template<size_t Count>
	static bool readEffectValue(const TiXmlElement& node, const char* name, float (&values)[Count])
	{
		const char* text = node.Attribute(name);
		if (text == nullptr)
			return false;

		const DKVector<DKString> tokens = StringUtil::splitWhitespace(text);
		if (tokens.size() != Count)
			return false;
		for (size_t i = 0; i < Count; ++i)
		{
			if (StringUtil::parseFloat(tokens[i], values[i]) == false)
				return false;
		}
		return true;
	}

	static bool readEffectCount(const TiXmlElement& node, const char* name, uint32& count)
	{
		int value = 0;
		const char* text = node.Attribute(name);
		if (text == nullptr || StringUtil::parseInt(text, value) == false || value <= 0)
			return false;
		count = static_cast<uint32>(value);
		return true;
	}

	static bool readEffectLayer(const TiXmlElement& node, EffectLayer& layer, uint32& instanceCount)
	{
		const DKString shape = node.Value();
		layer._ageRange = float2(0.0f, 1.0f);
		if (node.Attribute("AgeRange") != nullptr && readEffectValue(node, "AgeRange", layer._ageRange.m) == false)
			return false;
		if (layer._ageRange.x < 0.0f || layer._ageRange.x >= layer._ageRange.y || layer._ageRange.y > 1.0f)
			return false;
		if (readEffectValue(node, "Color", layer._color.m) == false || layer._color.x < 0 || layer._color.y < 0 || layer._color.z < 0)
			return false;

		if (shape == "Ribbon")
		{
			layer._shape = DK_EFFECT_RIBBON;
			instanceCount = 1;
			return node.Attribute("AgeRange") == nullptr &&
				readEffectValue(node, "EndColor", layer._endColor.m) && layer._endColor.x >= 0 && layer._endColor.y >= 0 && layer._endColor.z >= 0 &&
				readEffectValue(node, "Opacity", layer._opacity) && layer._opacity > 0 && layer._opacity <= 1 &&
				readEffectValue(node, "EdgeWidthRatio", layer._edgeWidthRatio) && layer._edgeWidthRatio > 0 && layer._edgeWidthRatio < 1 &&
				readEffectValue(node, "EdgeIntensity", layer._edgeIntensity) && layer._edgeIntensity >= 0 &&
				readEffectValue(node, "TaperRatio", layer._taperRatio) && layer._taperRatio >= 0 && layer._taperRatio <= 1 &&
				readEffectValue(node, "Power", layer._power) && layer._power > 0;
		}

		if (shape == "Particles" || shape == "Billboard" || shape == "Spray")
		{
			const auto readRange = [&node](const char* name, float2& range)
			{
				return readEffectValue(node, name, range.m) && range.x >= 0.0f && range.y >= range.x;
			};
			if (readEffectCount(node, "Count", instanceCount) == false ||
				readRange("LifetimeRatio", layer._lifetimeRatio) == false || layer._lifetimeRatio.x <= 0 || layer._lifetimeRatio.y > 1 ||
				readRange("TravelWorld", layer._travelWorld) == false ||
				readRange("HalfWidthWorld", layer._halfWidthWorld) == false || layer._halfWidthWorld.x <= 0 ||
				readEffectValue(node, "StartRadiusWorld", layer._startRadiusWorld) == false || layer._startRadiusWorld < 0 ||
				readEffectValue(node, "Drag", layer._drag) == false || layer._drag <= 0)
				return false;

			if (shape == "Billboard")
			{
				layer._shape = DK_EFFECT_BILLBOARD;
				const char* aligned = node.Attribute("TerrainAligned");
				if (aligned != nullptr && StringUtil::strcmp(aligned, "True") != 0 && StringUtil::strcmp(aligned, "False") != 0)
					return false;
				layer._terrainAligned = aligned != nullptr && StringUtil::strcmp(aligned, "True") == 0;
				return readEffectCount(node, "FrameColumns", layer._frameColumnCount) && readEffectCount(node, "FrameRows", layer._frameRowCount) &&
					layer._frameColumnCount <= UINT32_MAX / layer._frameRowCount &&
					readRange("HalfHeightWorld", layer._halfHeightWorld) && layer._halfHeightWorld.x > 0 &&
					readRange("RiseWorld", layer._riseWorld) && readRange("AlphaRange", layer._alphaRange) && layer._alphaRange.x < layer._alphaRange.y && layer._alphaRange.y <= 1 &&
					readEffectValue(node, "Opacity", layer._opacity) && layer._opacity > 0 && layer._opacity <= 1 &&
					readEffectValue(node, "DepthFadeWorld", layer._depthFadeWorld) && layer._depthFadeWorld > 0 &&
					readEffectValue(node, "SpinRadians", layer._spinRadians) &&
					readEffectValue(node, "FadeInRatio", layer._fadeInRatio) && layer._fadeInRatio > 0 && layer._fadeInRatio < 1;
			}

			if (shape == "Spray")
			{
				layer._shape = DK_EFFECT_SPRAY;
				return readRange("HalfLengthWorld", layer._halfLengthWorld) &&
					readEffectValue(node, "Opacity", layer._opacity) && layer._opacity > 0 && layer._opacity <= 1 &&
					readEffectValue(node, "SpreadRadians", layer._spreadRadians) && layer._spreadRadians > 0 &&
					readEffectValue(node, "DropWorld", layer._dropWorld) && layer._dropWorld >= 0 &&
					readEffectValue(node, "MinHalfWidthPixels", layer._minHalfWidthPixels) && layer._minHalfWidthPixels >= 0;
			}

			layer._shape = DK_EFFECT_PARTICLES;
			return readRange("HalfLengthWorld", layer._halfLengthWorld) && readRange("Intensity", layer._intensity) &&
				readEffectValue(node, "EndColor", layer._endColor.m) && layer._endColor.x >= 0 && layer._endColor.y >= 0 && layer._endColor.z >= 0 &&
				readEffectValue(node, "DropWorld", layer._dropWorld) &&
				readEffectValue(node, "StretchRatio", layer._stretchRatio) && layer._stretchRatio > 0 && layer._stretchRatio <= 1 &&
				readEffectValue(node, "MinHalfWidthPixels", layer._minHalfWidthPixels) && layer._minHalfWidthPixels >= 0 &&
				readEffectValue(node, "Falloff", layer._falloff) && layer._falloff > 0;
		}

		instanceCount = 1;
		if (readEffectValue(node, "Intensity", layer._intensity.x) == false || layer._intensity.x < 0 ||
			readEffectValue(node, "Decay", layer._decay) == false || layer._decay < 0 ||
			readEffectValue(node, "Power", layer._power) == false || layer._power <= 0)
			return false;
		if (shape == "Ring")
		{
			layer._shape = DK_EFFECT_RING;
			return readEffectValue(node, "RadiusWorld", layer._radiusWorld.m) && layer._radiusWorld.x >= 0 && layer._radiusWorld.y >= 0 &&
				readEffectValue(node, "HalfWidthWorld", layer._halfWidthWorld.m) && layer._halfWidthWorld.x > 0 && layer._halfWidthWorld.y > 0 &&
				readEffectValue(node, "HighlightDirection", layer._highlightDirection.m) &&
				readEffectValue(node, "HighlightIntensity", layer._highlightIntensity) && layer._highlightIntensity >= 0;
		}
		if (readEffectValue(node, "Falloff", layer._falloff) == false || layer._falloff <= 0)
			return false;
		if (shape == "Glow")
		{
			layer._shape = DK_EFFECT_GLOW;
			return readEffectValue(node, "RadiusWorld", layer._radiusWorld.x) &&
				readEffectValue(node, "FadeStartWorld", layer._fadeStartWorld) &&
				layer._fadeStartWorld >= 0 && layer._fadeStartWorld < layer._radiusWorld.x;
		}
		if (shape == "Flare")
		{
			layer._shape = DK_EFFECT_FLARE;
			return readEffectValue(node, "HalfLengthWorld", layer._halfLengthWorld.x) && layer._halfLengthWorld.x > 0 &&
				readEffectValue(node, "HalfWidthWorld", layer._halfWidthWorld.x) && layer._halfWidthWorld.x > 0;
		}
		return false;
	}

	Ref<const EffectResource> ResourceManager::loadEffect(const DKString& effectPath)
	{
		if (checkResourcePathEmpty(effectPath))
			return nullptr;
		const uint64 pathHash = StringUtil::registerHash(effectPath);
		const auto cached = _effectContainer.find(pathHash);
		if (cached != _effectContainer.end())
			return cached->second;

		FileReader reader;
		DKString text;
		if (reader.open(GlobalPath::makeResourceFullPath(effectPath).c_str()) == false || reader.readText(text) == false)
		{
			DK_ASSERT_LOG(false, "Effect file load failed: %s", effectPath.c_str());
			return nullptr;
		}
		TiXmlDocument document;
		document.Parse(text.c_str());
		const TiXmlElement* root = document.FirstChildElement("Effect");
		const Ref<EffectResource> resource = makeRef<EffectResource>();
		if (document.Error() || root == nullptr || root->FirstChildElement() == nullptr ||
			readEffectValue(*root, "DurationSeconds", resource->_durationSeconds) == false || resource->_durationSeconds <= 0 ||
			readEffectValue(*root, "FadeStartRatio", resource->_fadeStartRatio) == false || resource->_fadeStartRatio < 0 || resource->_fadeStartRatio >= 1)
		{
			DK_ASSERT_LOG(false, "Invalid effect duration, fade or layers: %s", effectPath.c_str());
			return nullptr;
		}

		RenderModule& renderModule = DuckingEngine::getInstance().GetRenderModuleWritable();
		DKVector<EffectLayer> layers;
		for (const TiXmlElement* node = root->FirstChildElement(); node != nullptr; node = node->NextSiblingElement())
		{
			EffectLayer layer = {};
			uint32 instanceCount = 0;
			if (readEffectLayer(*node, layer, instanceCount) == false || instanceCount > UINT32_MAX - resource->_instanceCount)
			{
				DK_ASSERT_LOG(false, "Invalid effect layer %s: %s(%d)", node->Value(), effectPath.c_str(), node->Row());
				return nullptr;
			}
			if (layer._shape == DK_EFFECT_RIBBON)
			{
				if (layers.empty() == false || node->NextSiblingElement() != nullptr)
				{
					DK_ASSERT_LOG(false, "Ribbon requires its own sample stream: %s(%d)", effectPath.c_str(), node->Row());
					return nullptr;
				}
				resource->_isRibbon = true;
			}
			if (layer._shape == DK_EFFECT_BILLBOARD)
			{
				const char* texturePath = node->Attribute("Texture");
				if (texturePath == nullptr || *texturePath == '\0')
				{
					DK_ASSERT_LOG(false, "Missing billboard texture: %s(%d)", effectPath.c_str(), node->Row());
					return nullptr;
				}
				const ITextureRef texture = renderModule.loadAndCreateTexture(texturePath);
				if (texture == nullptr)
				{
					DK_ASSERT_LOG(false, "Billboard texture load failed: %s", texturePath);
					return nullptr;
				}
				layer._textureIndex = texture->getSRV();
				resource->_textures.push_back(texture);
			}
			resource->_instanceCount += instanceCount;
			layer._endInstanceIndex = resource->_instanceCount;
			layers.push_back(layer);
		}

		resource->_effectLayers = renderModule.createStructuredBuffer(layers.data(), sizeof(EffectLayer), static_cast<uint32>(layers.size()), DK_DEBUG_NAME(L"EffectLayers"));
		if (resource->_effectLayers == nullptr)
			return nullptr;
		_effectContainer.emplace(pathHash, resource);
		return resource;
	}

	float2 parseFloat2FromString(const DKString& str)
	{
		const DKVector<DKString> tokens = StringUtil::split(str, " ");
		return float2(
			StringUtil::atof(tokens[0].c_str()),
			StringUtil::atof(tokens[1].c_str())
		);
	}
	const bool LoadSkeletonInternal(const DKString& skeletonPath, SkeletonRef& outSkeleton)
	{
		ScopeString<DK_MAX_PATH> skeletonFullPath = GlobalPath::makeResourceFullPath(skeletonPath);

		TiXmlDocument doc;
		if (doc.LoadFile(skeletonFullPath.c_str()) == false)
		{
			DK_ASSERT_LOG(false, "Skeleton XML 로딩에 실패!, %s", doc.ErrorDesc());
			return false;
		}

		TiXmlElement* rootNode = doc.FirstChildElement("Skeleton");
		if (rootNode == nullptr)
		{
			DK_ASSERT_LOG(false, "Skeleton XML의 RootNode가 Skeleton이 아닙니다.");
			return false;
		}

		TiXmlAttribute* boneCountAttr = rootNode->FirstAttribute();
		if (boneCountAttr == nullptr)
		{
			DK_ASSERT_LOG(false, "BoneCount Attribute를 찾을 수 없습니다.");
			return false;
		}

		uint32 boneCount = atoi(boneCountAttr->Value());
		if (boneCount == 0 || boneCount > Bone::kMaxBoneCount)
		{
			DK_ASSERT_LOG(false, "BoneCount가 0입니다.");
			return false;
		}

		DKVector<Bone> bones;
		bones.reserve(boneCount);
		DKHashMap<uint64, uint32> boneIndices;
		boneIndices.reserve(boneCount);
		for (TiXmlElement* boneNode = rootNode->FirstChildElement(); boneNode != nullptr; boneNode = boneNode->NextSiblingElement())
		{
			const char* boneName = boneNode->Attribute("Name");
			const char* parentBoneName = boneNode->Attribute("Parent") != nullptr ? boneNode->Attribute("Parent") : "";

			TiXmlElement* positionNode = boneNode->FirstChildElement("Position");
			TiXmlElement* rotationNode = boneNode->FirstChildElement("Rotation");
			TiXmlElement* scaleNode = boneNode->FirstChildElement("Scale");
			if (positionNode == nullptr || rotationNode == nullptr || scaleNode == nullptr)
			{
				DK_ASSERT_LOG(false, "Transform노드를 Decompose할 수 없습니다.");
				return false;
			}

			DKString positionStr = positionNode->GetText();
			DKString rotationStr = rotationNode->GetText();
			DKString scaleStr = scaleNode->GetText();

			float3 position = StringUtil::parseFloat3FromString(positionStr);
			float3 scale = StringUtil::parseFloat3FromString(scaleStr);
			Quaternion rotation = StringUtil::parseQuaternionFromString(rotationStr);

			const uint32 currentBoneCount = static_cast<uint32>(bones.size());
			uint32 parentBoneIndex = Bone::kInvalidBoneIndex;
			const uint64 parentBoneNameHash = StringUtil::registerHash(parentBoneName);
			if (parentBoneNameHash != StringUtil::hash(""))
			{
				const DKHashMap<uint64, uint32>::const_iterator parent = boneIndices.find(parentBoneNameHash);
				if (parent == boneIndices.end())
				{
					DK_ASSERT_LOG(false, "Parent bone must appear before its children: %s", parentBoneName);
					return false;
				}
				parentBoneIndex = parent->second;
			}

			Bone bone(boneName, parentBoneName, parentBoneIndex, Transform(position, rotation, scale));
			const bool inserted = boneIndices.try_emplace(bone._boneNameHash, currentBoneCount).second;
			if (inserted == false)
			{
				DK_ASSERT_LOG(false, "Duplicate bone name: %s", boneName);
				return false;
			}
			bones.push_back(bone);

			float4x4 mat;
			bone._transform.tofloat4x4(mat);
		}

		outSkeleton->SetBones(bones);

		return true;
	}

	const ModelPropertyRef ResourceManager::loadModelProperty(const DKString& modelPropertyPath)
	{
		if (checkResourcePathEmpty(modelPropertyPath) == true)
			return nullptr;

		using FindResult = DKHashMap<uint64, ModelPropertyRef>::const_iterator;
		FindResult findResult = _modelPropertyContainer.find(StringUtil::registerHash(modelPropertyPath));
		if (findResult != _modelPropertyContainer.end())
			return (*findResult).second;

		// Load Modelproperty
		ScopeString<DK_MAX_PATH> modelPropertyFullPath = GlobalPath::makeResourceFullPath(modelPropertyPath);

		TiXmlDocument modelPropertyDocument;
		if (modelPropertyDocument.LoadFile(modelPropertyFullPath.c_str()) == false)
		{
			DK_ASSERT_LOG(false, "ModelProperty의 경로가 올바르지 않습니다. Path: %s, error: %s", modelPropertyPath.c_str(), modelPropertyDocument.ErrorDesc());
			// #todo- nullptr 내보낼 수 있어야함
		}

		const TiXmlElement* modelPropertyNode = modelPropertyDocument.RootElement();

		const TiXmlElement* subMeshArrNode = modelPropertyNode->FirstChildElement("SubMeshArr");
		const uint32 subMeshCount = atoi(subMeshArrNode->Attribute("Count"));
		DKVector<MaterialDefinition> materialDefinitionArr;
		materialDefinitionArr.reserve(subMeshCount);
		for (const TiXmlElement* subMeshNode = subMeshArrNode->ToElement()->FirstChildElement(); subMeshNode != nullptr; subMeshNode = subMeshNode->NextSiblingElement())
		{
			MaterialDefinition subMeshProperty;
			subMeshProperty.setMaterialName(subMeshNode->Attribute("Name"));
			const TiXmlElement* parametersNode = subMeshNode->FirstChildElement("Parameters");
			for (const TiXmlElement* parameterNode = parametersNode->FirstChildElement(); parameterNode != nullptr; parameterNode = parameterNode->NextSiblingElement())
			{
				MaterialParameterDefinition parameterDefinition;
				parameterDefinition.setName(parameterNode->Attribute("Name"));
				parameterDefinition._type = convertStringToEnum(parameterNode->Attribute("Type"));
				parameterDefinition._value = parameterNode->GetText();
				subMeshProperty._parameters.push_back(DK::move(parameterDefinition));
			}

			materialDefinitionArr.push_back(DK::move(subMeshProperty));
		}

		typedef DKPair<DKHashMap<uint64, ModelPropertyRef>::iterator, bool> InsertResult;
		InsertResult success = _modelPropertyContainer.insert(DKPair<uint64, ModelPropertyRef>(StringUtil::registerHash(modelPropertyPath), dk_new ModelProperty(materialDefinitionArr)));
		if (success.second == false)
		{
			DK_ASSERT_LOG(false, "Container Insert Failed");
			return nullptr;
		}

		return (*success.first).second;
	}

	const StaticMeshModelRef ResourceManager::loadStaticMesh(const DKString& modelPath, const ModelPropertyRef& modelProperty)
	{
		if (checkResourcePathEmpty(modelPath) == true)
			return nullptr;

		const DKHashMap<uint64, StaticMeshModelRef>::iterator findResult = _staticMeshModelContainer.find(StringUtil::registerHash(modelPath));
		if (findResult != _staticMeshModelContainer.end())
			return findResult->second;

		ScopeString<DK_MAX_PATH> modelFullPath = GlobalPath::makeResourceFullPath(modelPath);

		FileReader reader(modelFullPath.c_str());
		if (reader.isOpen() == false)
			return nullptr;

		uint64 bytesRead = 0;
		// SubMeshCount
		uint32 subMeshCount = 0;
		if (reader.read(&subMeshCount, sizeof(subMeshCount)) == false)
			return nullptr;
		bytesRead += sizeof(subMeshCount);
		if (subMeshCount == 0)
		{
			DK_ASSERT_LOG(false, "SubMesh 개수는 0개일 수 없습니다!");
			return nullptr;
		}

		const DKVector<MaterialDefinition>& materialDefinitionArr = modelProperty->get_materialDefinitionArr();
		const uint32 materialDefinitionCount = static_cast<const uint32>(materialDefinitionArr.size());
		if (subMeshCount != materialDefinitionCount)
		{
			// #todo- 개수가 다른 경우 DefaultMaterial을 생성해주어야할듯? MaterialEditor?
			DK_ASSERT_LOG(false, "SubMesh개수와 ModelProperty의 개수가 다릅니다.");
			return nullptr;
		}

		RenderModule& renderModule = DuckingEngine::getInstance().GetRenderModuleWritable();
		DKVector<StaticMeshModel::SubMeshType> subMeshArr;
		subMeshArr.reserve(subMeshCount);
		for (uint32 i = 0; i < subMeshCount; ++i)
		{
			uint32 indexCount = 0;
			if (reader.read(&indexCount, sizeof(indexCount)) == false)
				return nullptr;
			bytesRead += sizeof(indexCount);
			// indexBuffer
			DKVector<uint32> indexBufferData;
			indexBufferData.resize(indexCount);
			if (reader.read(indexBufferData.data(), indexBufferData.size() * sizeof(uint32)) == false)
				return nullptr;
			bytesRead += indexBufferData.size() * sizeof(uint32);

			uint32 vertexCount = 0;
			if (reader.read(&vertexCount, sizeof(vertexCount)) == false)
				return nullptr;
			bytesRead += sizeof(vertexCount);
			DKVector<StaticMeshModel::SubMeshType::VertexType> vertexBufferData;
			vertexBufferData.resize(vertexCount);
			if (reader.read(vertexBufferData.data(), vertexBufferData.size() * sizeof(StaticMeshModel::SubMeshType::VertexType)) == false)
				return nullptr;
			bytesRead += vertexBufferData.size() * sizeof(StaticMeshModel::SubMeshType::VertexType);

			VertexBufferViewRef vertexBufferView;
			IBufferRef vertexBuffer = renderModule.createVertexBuffer(vertexBufferData.data(), sizeof(StaticMeshModel::SubMeshType::VertexType), vertexCount, vertexBufferView, DK_DEBUG_NAME(L"StaticMesh_VertexBuffer"));
			if (vertexBuffer == nullptr)
				return nullptr;

			IndexBufferViewRef indexBufferView;
			IBufferRef indexBuffer = renderModule.createIndexBuffer(indexBufferData.data(), indexCount, indexBufferView, DK_DEBUG_NAME(L"StaticMesh_IndexBuffer"));
			if (indexBuffer == nullptr)
				return nullptr;

			Material* newMaterial = Material::createMaterial(materialDefinitionArr[i]);
			if (newMaterial == nullptr)
				return nullptr;

			StaticMeshModel::SubMeshType subMesh(
				DK::move(vertexBufferData), DK::move(indexBufferData),
				DK::move(vertexBuffer), DK::move(indexBuffer),
				DK::move(vertexBufferView), DK::move(indexBufferView),
				newMaterial
			);
			subMeshArr.push_back(DK::move(subMesh));
		}

		if (bytesRead != reader.size())
		{
			DK_ASSERT_LOG(false, "Mesh file size does not match its contents");
			return nullptr;
		}

		const DKPair<DKHashMap<uint64, StaticMeshModelRef>::iterator, bool> insertResult = _staticMeshModelContainer.insert(DKPair<uint64, StaticMeshModelRef>(StringUtil::registerHash(modelPath), dk_new StaticMeshModel(DK::move(subMeshArr))));
		if (insertResult.second == false)
		{
			DK_ASSERT_LOG(false, "Container Insert Failed!");
			return nullptr;
		}

		return insertResult.first->second;
	}

	const SkinnedMeshModelRef ResourceManager::loadSkinnedMesh(const DKString& modelPath, const ModelPropertyRef& modelProperty)
	{
		if (checkResourcePathEmpty(modelPath) == true)
			return nullptr;

		const DKHashMap<uint64, SkinnedMeshModelRef>::iterator findResult = _skinnedMeshModelContainer.find(StringUtil::registerHash(modelPath));
		if (findResult != _skinnedMeshModelContainer.end())
			return findResult->second;

		ScopeString<DK_MAX_PATH> modelFullPath = GlobalPath::makeResourceFullPath(modelPath);

		FileReader reader(modelFullPath.c_str());
		if (reader.isOpen() == false)
			return nullptr;

		uint64 bytesRead = 0;
		// SubMeshCount
		uint32 subMeshCount = 0;
		if (reader.read(&subMeshCount, sizeof(subMeshCount)) == false)
			return nullptr;
		DK_ASSERT_LOG(subMeshCount != 0, "SubMesh 개수는 0개일 수 없습니다!");
		bytesRead += sizeof(subMeshCount);

		const DKVector<MaterialDefinition>& materialDefinitionArr = modelProperty->get_materialDefinitionArr();
		const uint32 materialDefinitionCount = static_cast<const uint32>(materialDefinitionArr.size());
		if (subMeshCount != materialDefinitionCount)
		{
			// #todo- 개수가 다른 경우 DefaultMaterial을 생성해주어야할듯? MaterialEditor?
			DK_ASSERT_LOG(false, "SubMesh개수와 ModelProperty의 개수가 다릅니다.");
			return nullptr;
		}

		RenderModule& renderModule = DuckingEngine::getInstance().GetRenderModuleWritable();
		DKVector<SkinnedMeshModel::SubMeshType> subMeshArr;
		subMeshArr.reserve(subMeshCount);
		for (uint32 i = 0; i < subMeshCount; ++i)
		{
			uint32 indexCount = 0;
			if (reader.read(&indexCount, sizeof(indexCount)) == false)
				return nullptr;
			bytesRead += sizeof(indexCount);
			DKVector<uint32> indexBufferData;
			indexBufferData.resize(indexCount);
			if (reader.read(indexBufferData.data(), indexBufferData.size() * sizeof(uint32)) == false)
				return nullptr;
			bytesRead += indexBufferData.size() * sizeof(uint32);

			uint32 vertexCount = 0;
			if (reader.read(&vertexCount, sizeof(vertexCount)) == false)
				return nullptr;
			bytesRead += sizeof(vertexCount);
			DKVector<SkinnedMeshModel::SubMeshType::VertexType> vertexBufferData;
			vertexBufferData.resize(vertexCount);
			if (reader.read(vertexBufferData.data(), vertexBufferData.size() * sizeof(SkinnedMeshModel::SubMeshType::VertexType)) == false)
				return nullptr;
			bytesRead += vertexBufferData.size() * sizeof(SkinnedMeshModel::SubMeshType::VertexType);

#ifdef _DK_DEBUG_
			for (const SkinnedMeshVertex& vertex : vertexBufferData)
			{
				float sumWeight = 0.0f;
				for (uint32 i = 0; i < DK_MAX_SKINNING_COUNT; ++i)
				{
					sumWeight += vertex._boneWeights[i];

					if (vertex._boneIndices[i] == Bone::kInvalidBoneIndex)
						DK_ASSERT_LOG(vertex._boneWeights[i] == 0, "BoneIndex가 Invalid(Bone::kInvalidBoneIndex)한데 Weight(%f)가 존재합니다.", sumWeight);
				}
#define EPSILON 0.00001f
				DK_ASSERT_LOG(1.0f - sumWeight < EPSILON, "weight의 합이 1.0이 되지 않습니다.");
			}
#endif

			VertexBufferViewRef vertexBufferView;
			IBufferRef vertexBuffer = renderModule.createVertexBuffer(vertexBufferData.data(), sizeof(SkinnedMeshModel::SubMeshType::VertexType), vertexCount, vertexBufferView, DK_DEBUG_NAME(L"SkinnedMesh_VertexBuffer"));
			if (vertexBuffer == nullptr)
				return nullptr;

			IndexBufferViewRef indexBufferView;
			IBufferRef indexBuffer = renderModule.createIndexBuffer(indexBufferData.data(), indexCount, indexBufferView, DK_DEBUG_NAME(L"SkinnedMesh_IndexBuffer"));
			if (indexBuffer == nullptr)
				return nullptr;

			Material* newMaterial = Material::createMaterial(materialDefinitionArr[i]);
			if (newMaterial == nullptr)
				return nullptr;

			SkinnedMeshModel::SubMeshType subMesh(
				DK::move(vertexBufferData), DK::move(indexBufferData),
				DK::move(vertexBuffer), DK::move(indexBuffer),
				DK::move(vertexBufferView), DK::move(indexBufferView),
				newMaterial
			);
			subMeshArr.push_back(DK::move(subMesh));
		}

		if (bytesRead != reader.size())
		{
			DK_ASSERT_LOG(false, "Mesh file size does not match its contents");
			return nullptr;
		}

		const DKPair<DKHashMap<uint64, SkinnedMeshModelRef>::iterator, bool> insertResult = _skinnedMeshModelContainer.insert(DKPair<uint64, SkinnedMeshModelRef>(StringUtil::registerHash(modelPath), dk_new SkinnedMeshModel(DK::move(subMeshArr))));
		if (insertResult.second == false)
		{
			DK_ASSERT_LOG(false, "Container Insert Failed!");
			return nullptr;
		}

		return insertResult.first->second;
	}
	const bool ResourceManager::loadSkeleton(const DKString& skeletonPath, const SkinnedMeshModelRef& model, SkeletonRef& outSkeleton)
	{
		if (checkResourcePathEmpty(skeletonPath) == true)
			return false;

		typedef DKPair<DKHashMap<uint64, SkeletonRef>::iterator, bool> InsertResult;
		InsertResult success = _skeletonContainer.insert(DKPair<uint64, SkeletonRef>(StringUtil::registerHash(skeletonPath), dk_new Skeleton));
		if (success.second == false)
		{
			outSkeleton = success.first->second;
			return true;
		}

		SkeletonRef& skeleton = success.first->second;
		if (LoadSkeletonInternal(skeletonPath, skeleton) == false)
		{
			DK_ASSERT_LOG(true, "Skeleton Loading Failed. path: %s", skeletonPath.c_str());
			_skeletonContainer.erase(StringUtil::hash(skeletonPath));
			return false;
		}

		outSkeleton = success.first->second;
		return true;
	}
	const bool ResourceManager::loadAnimation(const DKString& animationPath, AnimationRef& outAnimation)
	{
		if (checkResourcePathEmpty(animationPath) == true)
			return false;

		typedef DKPair<DKHashMap<uint64, AnimationRef>::iterator, bool> InsertResult;
		InsertResult success = _animationContainer.insert(DKPair<uint64, AnimationRef>(StringUtil::registerHash(animationPath), dk_new Animation));
		if (success.second == false)
		{
			outAnimation = success.first->second;
			return true;
		}

		if (success.first->second->loadAnimatoin(animationPath) == false)
		{
			DK_ASSERT_LOG(true, "Animation Loading Failed. path: %s", animationPath.c_str());
			_animationContainer.erase(StringUtil::hash(animationPath));
			return false;
		}

		outAnimation = success.first->second;
		return true;
	}
}
