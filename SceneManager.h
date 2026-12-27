#pragma once

#include "Resource/Material/ShaderStructures.h"

#include "RenderModule.h"	// TODO: TextureResourceViewType때문에 있는데.. 분리하자
#include "Terrain.h"
#include "Resource/Material/GrassTiles.h"

namespace DK
{
	class Material;
	struct IBuffer;

	template<typename T> class MaterialParameterTemplate;
	using MaterialParameterTexture = MaterialParameterTemplate<ITextureRef>;

	class SceneManager
	{
	public:
		struct Mesh
		{
			Mesh()
			{}
			Mesh(IBufferRef&& vertexBuffer, IBufferRef&& indexBuffer, const VertexBufferViewRef& vertexBufferView, const IndexBufferViewRef& indexBufferView, const uint32 indexCount)
				: _vertexBuffer(DK::move(vertexBuffer))
				, _indexBuffer(DK::move(indexBuffer))
				, _vertexBufferView(vertexBufferView)
				, _indexBufferView(indexBufferView)
				, _indexCount(indexCount)
			{}

		public:
			IBufferRef _vertexBuffer;
			IBufferRef _indexBuffer;
			VertexBufferViewRef _vertexBufferView = nullptr;
			IndexBufferViewRef _indexBufferView = nullptr;
			uint32 _indexCount = 0;
		};

		struct PostProcess
		{
			Mesh _mesh;
		};
		struct Ocean
		{
			Mesh _mesh;

			// 스펙트럼이 주는 높이(m)에 곱하는 배율. 이전 정규화(750 / N²)와 같은 파도 크기가 되도록 750 / (N² · dk)로 정한 값이다(N = 512, dk = 2π / 타일 길이 512m).
			float _heightScale = 0.2331f;

			IBufferRef _initialSpectrumConstantBuffer;
			ITextureRef _h0[kFrameCount];
			ITextureRef _ht[kFrameCount * 2]; // *2 for Ping-pong
			ITextureRef _height[kFrameCount];
			ITextureRef _normal[kFrameCount];

			uint32 _currentReadTextureIndex = 0;
		};
		struct SkyDome
		{
			Mesh _tile;
			Mesh _filter;
			Mesh _trim;
			Mesh _cross;
			Mesh _seam;
		};
		struct Terrain
		{
            TerrainWorld _world;
            Streamer _streamer;

			struct TileCacheEntry
			{
				TileRequest _request;
				bool _valid = false;
				float _fade = 0;
			};
			TerrainStreamingConstants _streamingConstants;
			IBufferRef _streamingBuffer;
			ITextureRef _heightCache;
			ITextureRef _normalCache;
			ITextureRef _pageTable;
			ITextureRef _overviewHeightAtlas;
			ITextureRef _overviewNormalAtlas;
			DKVector<TileCacheEntry> _tileCacheEntries;
			uint32 _residentTileCount = 0;	// 현재 필요한 Tile 중 GPU 캐시에 올라온 개수
			uint32 _pendingTileCount = 0;	// 현재 필요한 Tile 중 로딩·업로드를 기다리는 개수
			static constexpr uint32 CACHE_SLOTS_PER_LOD = 72;

			static constexpr const uint32 PATCH_CELL_COUNT_PER_SIDE = 64;
			static constexpr const uint32 PATCH_VERTEX_COUNT_PER_SIDE = PATCH_CELL_COUNT_PER_SIDE + 1;
			static constexpr const uint32 CLIPMAP_VERT_RESOLUTION = PATCH_CELL_COUNT_PER_SIDE * 4 + 1 + 1;
			static constexpr const uint32 NUM_CLIPMAP_LEVELS = 10;
			static constexpr const float BASE_VERTEX_SPACING = 0.5f;

			Mesh _grid;
			Mesh _patch;
			Mesh _filter;
			Mesh _trim;
			Mesh _cross;
			Mesh _seam;
			Ptr<Material> _material;
			DKVector<IBufferRef> _terrainConstantBuffer;

			bool hasGrid() const { return _grid._indexCount != 0; }
		};
		struct Grass
		{
			static constexpr uint32 GRASS_INDEX_COUNT = GRASS_BLADE_COUNT * GRASS_BLADE_INDEX_COUNT;

			uint32 _tileGridSide = 0;
			float _grassMapOriginX = 0;
			float _grassMapOriginZ = 0;
			float _grassMapWidth = 0;
			float _grassMapDepth = 0;
			float _grassHeightMaskStrength = 0;
			float _grassAlbedoScale = 1;
			ITextureRef _placementTexture;
			IBufferRef _indexBuffer;
			IndexBufferViewRef _indexBufferView;
		};
		struct GBuffer
		{
			Mesh _mesh;
		};

	public:
		void loadOcean();
		void loadSkyDome();
		bool loadLevel(const DKString& levelPath);
		void prepareTerrainStreaming(double cameraX, double cameraZ, float deltaTime);
		void loadPostProcess();
		void loadGbuffer();

		SkyDome& getSkyDomeWritable() { return _skyDome; }
		Ocean& getOceanWritable() { return _ocean; }
		Terrain& getTerrainWritable() { return _terrain; }
		const Grass& getGrass() const { return _grass; }
		PostProcess& getPostProcessWritable() { return _postProcess; }
		GBuffer& getGBufferWritable() { return _gBuffer; }

	private:
		bool loadTerrain(const DKString& terrainWorld, const DKString& modelPropertyPath, const float2& terrainWorldOrigin, bool useGrid);
		bool loadGrass(const DKString& placementTexturePath, uint32 tileGridSide);
		bool initializeTerrainStreaming(const float2& terrainWorldOrigin);

	private:
		SkyDome _skyDome;
		Ocean _ocean;
		Terrain _terrain;
		Grass _grass;
		PostProcess _postProcess;
		GBuffer _gBuffer;
	};
}
