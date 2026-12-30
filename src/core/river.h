#pragma once

#include "core/mesh_decode.h"

#include <array>
#include <compare>
#include <cstdint>
#include <map>
#include <span>

namespace magnus
{
	// The squares of 4096 units that the game divides its world into.
	struct WorldCell
	{
		int x{ 0 };
		int y{ 0 };

		friend auto operator<=>(const WorldCell&, const WorldCell&) = default;
	};

	WorldCell CellAt(Vec3 place);

	// Lays the wave picture along the currents of rivers. A picture that drifts one way then runs downstream everywhere.
	// The game has a small picture of the current's direction for every cell with a river.
	class RiverCurrents
	{
	public:
		static constexpr int         kPictureSize = 64;
		static constexpr std::size_t kPictureBytes = kPictureSize * kPictureSize * 4;

		// The picture's rows run from north to south, its bytes are blue, green, red and alpha.
		void Learn(WorldCell cell, std::span<const std::uint8_t, kPictureBytes> picture);
		bool Knows(WorldCell cell) const;
		void Forget();
		// The first texture coordinate grows downstream, the second towards the left bank.
		void LayWaves(WorldCell cell, std::span<SceneVertex> vertices, const GameTransform& world) const;

	private:
		static constexpr int kSquares = kPictureSize / 2;
		static constexpr int kPoints = kSquares + 1;

		// One value for every corner of the squares, from the south-west, in widths of a square.
		using Heights = std::array<std::array<float, kPoints>, kPoints>;

		struct Lanes
		{
			Heights downstream{};
			Heights across{};
		};

		struct Current
		{
			float east{ 0.0f };
			float north{ 0.0f };
			float weight{ 0.0f };
		};

		using Currents = std::array<std::array<Current, kSquares>, kSquares>;

		static Currents Read(std::span<const std::uint8_t, kPictureBytes> picture);
		static float    Sample(const Heights& heights, float x, float y);
		// Finds heights that rise along the currents. They meet those of the neighbours that are already known.
		Heights Climb(WorldCell cell, const Currents& currents, Heights Lanes::*lane) const;

		std::map<WorldCell, Lanes> cells_;
	};
}
