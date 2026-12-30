#include "core/distant_land.h"

#include <doctest/doctest.h>

using namespace magnus;

namespace
{
	SceneVertex At(float x, float y)
	{
		SceneVertex vertex{};
		vertex.position[0] = x;
		vertex.position[1] = y;
		return vertex;
	}

	// One triangle below the detailed land, one that reaches out of it, one outside.
	DecodedMesh ThreeTriangles()
	{
		DecodedMesh mesh;
		mesh.vertices = { At(0, 0), At(100, 0), At(0, 100), At(30'000, 0), At(30'000, 100), At(30'100, 0) };
		return mesh;
	}

	const std::vector<std::uint32_t> kTriangles{ 0, 1, 2, 0, 1, 3, 3, 4, 5 };
}

TEST_CASE("the detailed land is a square of cells around the middle one")
{
	const auto land = DetailedLand::Around(4, -12, 5);
	CHECK(land.Covers({ 4 * 4096.0f + 2048, -12 * 4096.0f + 2048, 9'000 }));
	CHECK(land.Covers({ 2 * 4096.0f + 1, -12 * 4096.0f, 0 }));
	CHECK_FALSE(land.Covers({ 2 * 4096.0f - 1, -12 * 4096.0f, 0 }));
	CHECK(land.Reaches({ 0, -12 * 4096.0f, 0 }, 8'200));
	CHECK_FALSE(land.Reaches({ 0, -12 * 4096.0f, 0 }, 8'000));
}

TEST_CASE("distant land sinks below the detailed land and leaves out what nobody can see")
{
	auto mesh = ThreeTriangles();
	auto triangles = kTriangles;
	SinkCoveredLand(mesh, triangles, {}, DetailedLand::Around(0, 0, 5));
	CHECK(triangles == std::vector<std::uint32_t>{ 0, 1, 3, 3, 4, 5 });
	CHECK(mesh.vertices[0].position[2] == -230.0f);
	CHECK(mesh.vertices[3].position[2] == 0.0f);
}

TEST_CASE("the place of a distant shape counts, not only its vertices")
{
	auto          mesh = ThreeTriangles();
	auto          triangles = kTriangles;
	GameTransform world;
	world.translation = { -30'000, 0, 0 };
	SinkCoveredLand(mesh, triangles, world, DetailedLand::Around(0, 0, 5));
	CHECK(triangles == std::vector<std::uint32_t>{ 0, 1, 2, 0, 1, 3 });
}

TEST_CASE("distant water ends where its middle is covered")
{
	const auto mesh = ThreeTriangles();
	auto       triangles = kTriangles;
	DropCovered(mesh, triangles, {}, DetailedLand::Around(0, 0, 5));
	CHECK(triangles == std::vector<std::uint32_t>{ 3, 4, 5 });
}
