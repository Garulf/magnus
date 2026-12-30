#pragma once

#include "core/geometry.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace magnus
{
	// Same bytes as remixapi_HardcodedVertex, so a decoded mesh is submitted without a copy.
	struct SceneVertex
	{
		float         position[3];
		float         normal[3];
		float         texcoord[2];
		std::uint32_t color;
		std::uint32_t reserved[7];
	};
	static_assert(sizeof(SceneVertex) == 64);

	inline constexpr std::size_t kBonesPerVertex = 4;
	inline constexpr std::size_t kTerrainLayers = 6;
	using TerrainWeights = std::array<std::uint8_t, kTerrainLayers>;

	// Where Skyrim SE stores each attribute, read from the 64-bit vertex descriptor of a shape.
	struct VertexLayout
	{
		static constexpr std::uint32_t kAbsent = ~0u;

		static VertexLayout FromDescriptor(std::uint64_t descriptor);

		std::uint32_t stride{ 0 };
		std::uint32_t position{ kAbsent };
		std::uint32_t texcoord{ kAbsent };
		std::uint32_t normal{ kAbsent };
		std::uint32_t color{ kAbsent };
		std::uint32_t skinning{ kAbsent };
		std::uint32_t terrain{ kAbsent };
	};

	struct DecodedMesh
	{
		std::vector<SceneVertex>    vertices;
		std::vector<float>          boneWeights;
		std::vector<std::uint32_t>  boneIndices;
		std::vector<TerrainWeights> terrainWeights;

		bool Skinned() const { return !boneIndices.empty(); }
	};

	// How a material shifts its picture and repeats it over the surface.
	struct Tiling
	{
		std::array<float, 2> offset{ 0.0f, 0.0f };
		std::array<float, 2> repeats{ 1.0f, 1.0f };

		friend bool operator==(const Tiling&, const Tiling&) = default;
	};

	struct DecodeOptions
	{
		bool vertexColors{ true };
		// Without it the alpha of the vertex colours holds something else, such as how far a branch sways.
		bool vertexAlpha{ true };
		// Hair textures are grey. The green of the vertex colours says how much of this colour each vertex takes.
		std::optional<Vec3> hairTint{};
		// Face shapes keep positions apart from the other attributes, four floats per vertex.
		std::span<const float> separatePositions{};
		Tiling                 tiling{};
	};

	float HalfToFloat(std::uint16_t half);

	// Lays the picture of a surface as its material says now. `untiled` has the texture positions of the surface itself.
	void LayPicture(std::span<const SceneVertex> untiled, const Tiling& tiling, std::span<SceneVertex> out);

	// Empty when the descriptor names no positions or an attribute lies outside the stride.
	DecodedMesh DecodeVertices(const std::byte* data, std::size_t vertexCount, std::uint64_t descriptor,
		const DecodeOptions& options = {});

	// Widens the indices, drops broken triangles and flips the winding, since the traced axes mirror the world.
	void AppendTriangles(std::span<const std::uint16_t> source, std::size_t vertexCount, std::vector<std::uint32_t>& out);

	void FillMissingNormals(std::vector<SceneVertex>& vertices, std::span<const std::uint32_t> indices);

	// The ground textures of one patch of land: the first lies under the others, which each have a channel of the
	// vertex colours for their weight.
	inline constexpr std::size_t kMostBlendedLayers = 5;
	using BlendedLayers = std::vector<std::size_t>;

	// The layers that show anywhere on the patch, in the game's order. Without room for all, the faintest is left out.
	BlendedLayers LayersToBlend(std::span<const TerrainWeights> weights);

	// Writes each vertex's weights for the layers above the first into its colour, red first. The first takes the rest.
	void StoreWeights(const BlendedLayers& layers, std::span<const TerrainWeights> weights, std::span<SceneVertex> vertices);
}
