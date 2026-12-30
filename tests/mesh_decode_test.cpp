#include "core/mesh_decode.h"

#include <cstring>
#include <doctest/doctest.h>
#include <limits>

using namespace magnus;

namespace
{
	// Builds one vertex the way Skyrim lays it out, together with its descriptor.
	struct PackedVertex
	{
		std::vector<std::byte> bytes;
		std::uint64_t          descriptor{ 0 };

		template <class T>
		PackedVertex& Attribute(unsigned index, std::initializer_list<T> values)
		{
			if (index)
				descriptor |= static_cast<std::uint64_t>(bytes.size() / 4) << (4 * index + 4);
			descriptor |= std::uint64_t{ 1 } << (44 + index);
			const auto start = bytes.size();
			bytes.resize(start + values.size() * sizeof(T));
			std::memcpy(bytes.data() + start, std::data(values), values.size() * sizeof(T));
			descriptor = (descriptor & ~std::uint64_t{ 0xF }) | bytes.size() / 4;
			return *this;
		}
	};

	constexpr std::uint16_t kHalfOne = 0x3C00;
	constexpr std::uint16_t kHalfHalf = 0x3800;

	PackedVertex TypicalVertex()
	{
		PackedVertex vertex;
		vertex.Attribute<float>(0, { 1.0f, 2.0f, 3.0f, 0.0f })
			.Attribute<std::uint16_t>(1, { kHalfHalf, kHalfOne })
			.Attribute<std::uint8_t>(3, { 255, 128, 128, 0 })
			.Attribute<std::uint8_t>(4, { 0, 0, 0, 0 })
			.Attribute<std::uint8_t>(5, { 0x11, 0x22, 0x33, 0x44 });
		return vertex;
	}
}

TEST_CASE("half floats widen exactly")
{
	CHECK(HalfToFloat(kHalfOne) == 1.0f);
	CHECK(HalfToFloat(0xC000) == -2.0f);
	CHECK(HalfToFloat(0x0001) == 0x1p-24f);
	CHECK(HalfToFloat(0x7BFF) == 65504.0f);
	CHECK(HalfToFloat(0x7C00) == std::numeric_limits<float>::infinity());
}

TEST_CASE("a static vertex decodes to position, UV, normal and colour")
{
	const auto packed = TypicalVertex();
	const auto mesh = DecodeVertices(packed.bytes.data(), 1, packed.descriptor);
	REQUIRE(mesh.vertices.size() == 1);
	const auto& vertex = mesh.vertices[0];
	CHECK(vertex.position[0] == 1.0f);
	CHECK(vertex.position[2] == 3.0f);
	CHECK(vertex.texcoord[0] == 0.5f);
	CHECK(vertex.texcoord[1] == 1.0f);
	CHECK(vertex.normal[0] == doctest::Approx(1.0f).epsilon(1e-3));
	CHECK(vertex.color == 0x44112233u);
	CHECK_FALSE(mesh.Skinned());
}

TEST_CASE("a material repeats and shifts its picture")
{
	const auto packed = TypicalVertex();
	const auto mesh = DecodeVertices(packed.bytes.data(), 1, packed.descriptor, { .tiling = { .offset = { 0.25f, 0.0f }, .repeats = { 6.0f, 2.0f } } });
	CHECK(mesh.vertices[0].texcoord[0] == 3.25f);
	CHECK(mesh.vertices[0].texcoord[1] == 2.0f);
}

TEST_CASE("a picture moves over a surface the way it was laid at first")
{
	const auto   packed = TypicalVertex();
	const Tiling tiling{ .offset = { 0.25f, 0.5f }, .repeats = { 6.0f, 2.0f } };
	const auto   untiled = DecodeVertices(packed.bytes.data(), 1, packed.descriptor);
	const auto   laid = DecodeVertices(packed.bytes.data(), 1, packed.descriptor, { .tiling = tiling });
	auto         moved = untiled;
	LayPicture(untiled.vertices, tiling, moved.vertices);
	CHECK(moved.vertices[0].texcoord[0] == laid.vertices[0].texcoord[0]);
	CHECK(moved.vertices[0].texcoord[1] == laid.vertices[0].texcoord[1]);
}

TEST_CASE("vertex colours can be turned off")
{
	const auto packed = TypicalVertex();
	const auto mesh = DecodeVertices(packed.bytes.data(), 1, packed.descriptor, { .vertexColors = false });
	CHECK(mesh.vertices[0].color == 0xFFFFFFFFu);
}

TEST_CASE("vertex alpha is opaque where the game does not use it")
{
	const auto packed = TypicalVertex();
	const auto mesh = DecodeVertices(packed.bytes.data(), 1, packed.descriptor, { .vertexAlpha = false });
	CHECK(mesh.vertices[0].color == 0xFF112233u);
}

TEST_CASE("hair takes its tint by the green of the vertex colour")
{
	PackedVertex packed;
	packed.Attribute<float>(0, { 0, 0, 0, 0 }).Attribute<std::uint8_t>(5, { 9, 255, 9, 0x44 });
	const DecodeOptions options{ .hairTint = Vec3{ 1.0f, 0.6f, 0.2f } };
	CHECK(DecodeVertices(packed.bytes.data(), 1, packed.descriptor, options).vertices[0].color == 0x44FF9933u);

	PackedVertex untinted;
	untinted.Attribute<float>(0, { 0, 0, 0, 0 }).Attribute<std::uint8_t>(5, { 9, 0, 9, 0x44 });
	CHECK(DecodeVertices(untinted.bytes.data(), 1, untinted.descriptor, options).vertices[0].color == 0x44FFFFFFu);

	PackedVertex plain;
	plain.Attribute<float>(0, { 0, 0, 0, 0 });
	CHECK(DecodeVertices(plain.bytes.data(), 1, plain.descriptor, options).vertices[0].color == 0xFFFF9933u);
}

TEST_CASE("bone weights are normalized and never empty")
{
	PackedVertex packed;
	packed.Attribute<float>(0, { 0, 0, 0, 0 }).Attribute<std::uint16_t>(6, { kHalfOne, kHalfOne, 0, 0 });
	packed.bytes.insert(packed.bytes.end(), { std::byte{ 7 }, std::byte{ 200 }, std::byte{ 0 }, std::byte{ 0 } });
	packed.descriptor = (packed.descriptor & ~std::uint64_t{ 0xF }) | packed.bytes.size() / 4;

	auto mesh = DecodeVertices(packed.bytes.data(), 1, packed.descriptor);
	REQUIRE(mesh.Skinned());
	CHECK(mesh.boneWeights == std::vector<float>{ 0.5f, 0.5f, 0.0f, 0.0f });
	CHECK(mesh.boneIndices == std::vector<std::uint32_t>{ 7, 200, 0, 0 });

	std::memset(packed.bytes.data() + 16, 0, 8);
	mesh = DecodeVertices(packed.bytes.data(), 1, packed.descriptor);
	CHECK(mesh.boneWeights == std::vector<float>{ 1.0f, 0.0f, 0.0f, 0.0f });
}

TEST_CASE("face shapes take their positions from the separate stream")
{
	PackedVertex packed;
	packed.Attribute<std::uint16_t>(1, { 0, 0 });
	const float positions[]{ 4.0f, 5.0f, 6.0f, 1.0f };
	const auto  mesh = DecodeVertices(packed.bytes.data(), 1, packed.descriptor, { .separatePositions = positions });
	REQUIRE(mesh.vertices.size() == 1);
	CHECK(mesh.vertices[0].position[1] == 5.0f);

	CHECK(DecodeVertices(packed.bytes.data(), 1, packed.descriptor).vertices.empty());
	CHECK(DecodeVertices(packed.bytes.data(), 2, packed.descriptor, { .separatePositions = positions }).vertices.empty());
}

TEST_CASE("a descriptor that points outside the vertex is refused")
{
	auto packed = TypicalVertex();
	packed.descriptor = (packed.descriptor & ~std::uint64_t{ 0xF }) | 5;
	CHECK(DecodeVertices(packed.bytes.data(), 1, packed.descriptor).vertices.empty());
}

TEST_CASE("triangles are flipped, and broken ones are dropped")
{
	const std::uint16_t        source[]{ 0, 1, 2, 0, 0, 1, 1, 2, 9 };
	std::vector<std::uint32_t> indices;
	AppendTriangles(source, 3, indices);
	CHECK(indices == std::vector<std::uint32_t>{ 0, 2, 1 });
}

TEST_CASE("missing normals point out of the game's front faces")
{
	std::vector<SceneVertex> vertices(3);
	vertices[1].position[0] = 1.0f;
	vertices[2].position[1] = 1.0f;
	const std::uint16_t        counterClockwise[]{ 0, 1, 2 };
	std::vector<std::uint32_t> indices;
	AppendTriangles(counterClockwise, 3, indices);
	FillMissingNormals(vertices, indices);
	CHECK(vertices[0].normal[2] == 1.0f);

	vertices[0].normal[2] = 0.0f;
	vertices[0].normal[0] = 1.0f;
	FillMissingNormals(vertices, indices);
	CHECK(vertices[0].normal[0] == 1.0f);
}

TEST_CASE("only ground textures that show somewhere are blended")
{
	const TerrainWeights weights[]{ { 255 }, { 200, 0, 55 }, { 0, 0, 0, 0, 0, 255 } };
	CHECK(LayersToBlend(weights) == BlendedLayers{ 0, 2, 5 });
	CHECK(LayersToBlend({}) == BlendedLayers{ 0 });
}

TEST_CASE("a patch with six ground textures loses the faintest")
{
	const TerrainWeights weights[]{ { 50, 60, 10, 40, 45, 50 } };
	CHECK(LayersToBlend(weights) == BlendedLayers{ 0, 1, 3, 4, 5 });
}

TEST_CASE("the vertex colours carry the weights of the textures above the first")
{
	const TerrainWeights weights[]{ { 255 }, { 0, 0, 255 }, { 55, 0, 100, 0, 0, 100 }, {} };
	SceneVertex          vertices[4]{};
	StoreWeights({ 0, 2, 5 }, weights, vertices);
	CHECK(vertices[0].color == 0x00000000u);
	CHECK(vertices[1].color == 0x00FF0000u);
	CHECK(vertices[2].color == 0x00646400u);
	CHECK(vertices[3].color == 0x00000000u);

	const TerrainWeights strong[]{ { 0, 0, 0, 0, 0, 80 } };
	StoreWeights({ 0, 1, 2, 3, 5 }, strong, { vertices, 1 });
	CHECK(vertices[0].color == 0xFF000000u);
}

TEST_CASE("the weights left after dropping a texture still cover the ground")
{
	const TerrainWeights weights[]{ { 0, 100, 55, 100 } };
	SceneVertex          vertices[1]{};
	StoreWeights({ 1, 3 }, weights, vertices);
	CHECK(vertices[0].color == 0x007F0000u);
}
