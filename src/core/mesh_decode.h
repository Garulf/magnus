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

	struct DecodeOptions
	{
		bool vertexColors{ true };
		// Without it the alpha of the vertex colours holds something else, such as how far a branch sways.
		bool vertexAlpha{ true };
		// Hair textures are grey. The green of the vertex colours says how much of this colour each vertex takes.
		std::optional<Vec3> hairTint{};
		// Face shapes keep positions apart from the other attributes, four floats per vertex.
		std::span<const float> separatePositions{};
	};

	float HalfToFloat(std::uint16_t half);

	// Empty when the descriptor names no positions or an attribute lies outside the stride.
	DecodedMesh DecodeVertices(const std::byte* data, std::size_t vertexCount, std::uint64_t descriptor,
		const DecodeOptions& options = {});

	// Widens the indices, drops broken triangles and flips the winding, since the traced axes mirror the world.
	void AppendTriangles(std::span<const std::uint16_t> source, std::size_t vertexCount, std::vector<std::uint32_t>& out);

	void FillMissingNormals(std::vector<SceneVertex>& vertices, std::span<const std::uint32_t> indices);

	// One index list per terrain layer; each triangle goes to the layer that covers most of it.
	std::array<std::vector<std::uint32_t>, kTerrainLayers> SplitByDominantLayer(
		std::span<const std::uint32_t> indices, std::span<const TerrainWeights> weights);
}
