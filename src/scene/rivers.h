#pragma once

#include "core/river.h"
#include "game_headers.h"

#include <set>

namespace magnus
{
	// Reads the game's pictures of its rivers' currents, one per cell, when the water of a cell is first seen.
	class Rivers
	{
	public:
		// Lays a cell's waves along its river. False if the game knows of no current there.
		bool LayWaves(const RE::BSTriShape& plane, std::span<SceneVertex> vertices);

	private:
		bool Learn(WorldCell cell);

		RiverCurrents            currents_;
		std::set<WorldCell>      still_;
		const RE::TESWorldSpace* world_{ nullptr };
	};
}
