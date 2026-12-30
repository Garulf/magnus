#include "core/distant_land.h"

#include <cmath>

namespace magnus
{
	namespace
	{
		constexpr float kSunkBy = 230.0f;

		Vec3 PositionOf(const SceneVertex& vertex)
		{
			return { vertex.position[0], vertex.position[1], vertex.position[2] };
		}

		template <class Unwanted>
		void DropTriangles(std::vector<std::uint32_t>& triangles, Unwanted&& unwanted)
		{
			std::size_t kept = 0;
			for (std::size_t i = 0; i + 2 < triangles.size(); i += 3) {
				const std::uint32_t a = triangles[i], b = triangles[i + 1], c = triangles[i + 2];
				if (unwanted(a, b, c))
					continue;
				triangles[kept++] = a;
				triangles[kept++] = b;
				triangles[kept++] = c;
			}
			triangles.resize(kept);
		}
	}

	DetailedLand DetailedLand::Around(int cellX, int cellY, int cellsAcross)
	{
		return { (static_cast<float>(cellX) + 0.5f) * kCellSize, (static_cast<float>(cellY) + 0.5f) * kCellSize,
			static_cast<float>(cellsAcross) * 0.5f * kCellSize };
	}

	bool DetailedLand::Covers(Vec3 point) const
	{
		return std::abs(point.x - centerX) < halfSize && std::abs(point.y - centerY) < halfSize;
	}

	bool DetailedLand::Reaches(Vec3 center, float radius) const
	{
		return std::abs(center.x - centerX) < halfSize + radius && std::abs(center.y - centerY) < halfSize + radius;
	}

	void SinkCoveredLand(DecodedMesh& mesh, std::vector<std::uint32_t>& triangles, const GameTransform& world, const DetailedLand& detailed)
	{
		std::vector<bool> covered(mesh.vertices.size());
		for (std::size_t i = 0; i < covered.size(); ++i) {
			covered[i] = detailed.Covers(world.Apply(PositionOf(mesh.vertices[i])));
			if (covered[i])
				mesh.vertices[i].position[2] -= kSunkBy;
		}
		DropTriangles(triangles, [&](auto a, auto b, auto c) { return covered[a] && covered[b] && covered[c]; });
	}

	void DropCovered(const DecodedMesh& mesh, std::vector<std::uint32_t>& triangles, const GameTransform& world, const DetailedLand& detailed)
	{
		DropTriangles(triangles, [&](auto a, auto b, auto c) {
			const Vec3 sum = PositionOf(mesh.vertices[a]) + PositionOf(mesh.vertices[b]) + PositionOf(mesh.vertices[c]);
			return detailed.Covers(world.Apply(sum * (1.0f / 3.0f)));
		});
	}
}
