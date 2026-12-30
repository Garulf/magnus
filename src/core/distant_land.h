#pragma once

#include "core/geometry.h"
#include "core/mesh_decode.h"

#include <cstdint>
#include <span>
#include <vector>

namespace magnus
{
	inline constexpr float kCellSize = 4096.0f;

	// The square of land the game shows in full detail. Its distant stand-ins lie below it.
	struct DetailedLand
	{
		float centerX{ 0 };
		float centerY{ 0 };
		float halfSize{ 0 };

		static DetailedLand Around(int cellX, int cellY, int cellsAcross);

		bool Covers(Vec3 point) const;
		// Whether a round thing may reach into the square.
		bool Reaches(Vec3 center, float radius) const;

		friend bool operator==(const DetailedLand&, const DetailedLand&) = default;
	};

	// Lowers distant land where the detailed land covers it, as the game does, and drops the triangles wholly below.
	void SinkCoveredLand(DecodedMesh& mesh, std::vector<std::uint32_t>& triangles, const GameTransform& world, const DetailedLand& detailed);

	// Drops the triangles whose middle the detailed land covers.
	void DropCovered(const DecodedMesh& mesh, std::vector<std::uint32_t>& triangles, const GameTransform& world, const DetailedLand& detailed);
}
