#pragma once

#include "Resource/Material/ShaderStructures.h"

namespace DK
{
	class Material;
	struct IBuffer;

	template<typename T>
	class SubMesh
	{
	public:
		using VertexType = T;

	public:
		SubMesh(
			const DKVector<VertexType>&& vertices, const DKVector<uint32>&& indices,
			IBufferRef&& vertexBuffer, IBufferRef&& indexBuffer,
			const VertexBufferViewRef&& vertexBufferView, const IndexBufferViewRef&& indexBufferView, 
			Material* material)
			: _vertices(DK::move(vertices))
			, _indices(DK::move(indices))
			, _vertexBuffer(DK::move(vertexBuffer))
			, _indexBuffer(DK::move(indexBuffer))
			, _vertexBufferView(DK::move(vertexBufferView))
			, _indexBufferView(DK::move(indexBufferView))
			, _material(material)
		{}
		SubMesh(SubMesh&& rhs)
			: _vertices(DK::move(rhs._vertices))
			, _indices(DK::move(rhs._indices))
			, _vertexBuffer(DK::move(rhs._vertexBuffer))
			, _indexBuffer(DK::move(rhs._indexBuffer))
			, _vertexBufferView(DK::move(rhs._vertexBufferView))
			, _indexBufferView(DK::move(rhs._indexBufferView))
			, _material(rhs._material.relocate())
		{}

	public:
		const DKVector<VertexType> _vertices;
		const DKVector<uint32> _indices;
		IBufferRef _vertexBuffer;
		IBufferRef _indexBuffer;
		const VertexBufferViewRef _vertexBufferView;
		const IndexBufferViewRef _indexBufferView;
		Ptr<Material> _material;
	};

	// 모델 공간을 XZ 격자로 나눈 한 칸에 모인 잎. 수관 지도를 만들 때 쓴다.
	struct FoliageColumn
	{
		float _x = 0.0f;
		float _z = 0.0f;
		float _bottom = FLT_MAX;
		float _top = -FLT_MAX;
		float _projectedLeafArea = 0.0f;	// 잎이 임의의 방향을 볼 때 한 방향에서 보이는 평균 면적(m^2)
	};

	class StaticMeshModel
	{
	public:
		using SubMeshType = SubMesh<StaticMeshVertex>;

	public:
		StaticMeshModel(DKVector<SubMeshType>&& subMeshArr, DKVector<FoliageColumn>&& foliageColumns = {})
			: _subMeshArr(DK::move(subMeshArr)), _foliageColumns(DK::move(foliageColumns))
		{}

	private:
		DK_REFLECTION_VECTOR_PROPERTY(SubMeshType, _subMeshArr);
		DK_REFLECTION_VECTOR_PROPERTY(FoliageColumn, _foliageColumns);
	};

	class SkinnedMeshModel
	{
	public:
		using SubMeshType = SubMesh<SkinnedMeshVertex>;

	public:
		SkinnedMeshModel(DKVector<SubMeshType>&& subMeshArr)
			: _subMeshArr(DK::move(subMeshArr))
		{}

	private:
		DK_REFLECTION_VECTOR_PROPERTY(SubMeshType, _subMeshArr);
	};
}
