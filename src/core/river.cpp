#include "core/river.h"

#include "core/water.h"

#include <algorithm>
#include <cmath>

namespace magnus
{
	namespace
	{
		constexpr float kCellSize = 4096.0f;
		// Outside the river the picture holds filler or noise. The water there lies under the land.
		constexpr float kWeightOffRiver = 0.002f;
		constexpr float kNoise = 0.6f;
		constexpr float kSteady = 0.95f;
		constexpr int   kSweeps = 600;
		constexpr float kOverRelaxation = 1.85f;
	}

	WorldCell CellAt(Vec3 place)
	{
		return { static_cast<int>(std::floor(place.x / kCellSize)), static_cast<int>(std::floor(place.y / kCellSize)) };
	}

	bool RiverCurrents::Knows(WorldCell cell) const
	{
		return cells_.contains(cell);
	}

	void RiverCurrents::Forget()
	{
		cells_.clear();
	}

	RiverCurrents::Currents RiverCurrents::Read(std::span<const std::uint8_t, kPictureBytes> picture)
	{
		const auto texel = [picture](int x, int y) {
			const int row = kPictureSize - 1 - std::clamp(y, 0, kPictureSize - 1);
			return picture.data() + (row * kPictureSize + std::clamp(x, 0, kPictureSize - 1)) * 4;
		};
		const auto isFiller = [&](int x, int y) {
			const auto* own = texel(x, y);
			for (const auto* other : { texel(x - 1, y), texel(x + 1, y), texel(x, y - 1), texel(x, y + 1) }) {
				if (other[1] != own[1] || other[2] != own[2])
					return false;
			}
			return true;
		};

		Currents currents;
		for (int y = 0; y < kSquares; ++y) {
			for (int x = 0; x < kSquares; ++x) {
				auto& square = currents[y][x];
				for (int i = 0; i < 4; ++i) {
					const int   column = x * 2 + i % 2;
					const int   row = y * 2 + i / 2;
					const auto* color = texel(column, row);
					square.east += (static_cast<float>(color[2]) / 255.0f * 2.0f - 1.0f) / 4.0f;
					square.north += (static_cast<float>(color[1]) / 255.0f * 2.0f - 1.0f) / 4.0f;
					square.weight += isFiller(column, row) ? 0.0f : 0.25f;
				}
			}
		}

		const auto painted = currents;
		for (int y = 0; y < kSquares; ++y) {
			for (int x = 0; x < kSquares; ++x) {
				float east = 0.0f, north = 0.0f;
				for (int row = y - 1; row <= y + 1; ++row) {
					for (int column = x - 1; column <= x + 1; ++column) {
						const auto& near = painted[std::clamp(row, 0, kSquares - 1)][std::clamp(column, 0, kSquares - 1)];
						east += near.east / 9.0f;
						north += near.north / 9.0f;
					}
				}
				const float agreement = std::clamp((std::hypot(east, north) - kNoise) / (kSteady - kNoise), 0.0f, 1.0f);
				currents[y][x].weight = currents[y][x].weight * agreement + kWeightOffRiver;
			}
		}
		return currents;
	}

	RiverCurrents::Heights RiverCurrents::Climb(WorldCell cell, const Currents& currents, Heights Lanes::*lane) const
	{
		constexpr int kLast = kPoints - 1;

		Heights                                       heights{};
		std::array<std::array<bool, kPoints>, kPoints> known{};
		const auto                                    neighbour = [this](int x, int y) {
            const auto found = cells_.find({ x, y });
            return found == cells_.end() ? nullptr : &found->second;
		};
		const auto* west = neighbour(cell.x - 1, cell.y);
		const auto* east = neighbour(cell.x + 1, cell.y);
		const auto* south = neighbour(cell.x, cell.y - 1);
		const auto* north = neighbour(cell.x, cell.y + 1);
		const auto  learn = [&](int x, int y, float height) {
            heights[y][x] = height;
            known[y][x] = true;
		};
		for (int i = 0; i < kPoints; ++i) {
			if (west)
				learn(0, i, (west->*lane)[i][kLast]);
			if (east)
				learn(kLast, i, (east->*lane)[i][0]);
			if (south)
				learn(i, 0, (south->*lane)[kLast][i]);
			if (north)
				learn(i, kLast, (north->*lane)[0][i]);
		}

		float slopeEast = 0.0f, slopeNorth = 0.0f, weight = 0.0f;
		for (const auto& row : currents) {
			for (const auto& square : row) {
				slopeEast += square.east * square.weight;
				slopeNorth += square.north * square.weight;
				weight += square.weight;
			}
		}
		slopeEast /= weight;
		slopeNorth /= weight;
		float lift = 0.0f;
		int   met = 0;
		for (int y = 0; y < kPoints; ++y) {
			for (int x = 0; x < kPoints; ++x) {
				if (known[y][x]) {
					lift += heights[y][x] - slopeEast * static_cast<float>(x) - slopeNorth * static_cast<float>(y);
					++met;
				}
			}
		}
		if (met > 0)
			lift /= static_cast<float>(met);
		for (int y = 0; y < kPoints; ++y) {
			for (int x = 0; x < kPoints; ++x) {
				if (!known[y][x])
					heights[y][x] = slopeEast * static_cast<float>(x) + slopeNorth * static_cast<float>(y) + lift;
			}
		}

		const auto squareAt = [&currents](int x, int y) {
			return x >= 0 && y >= 0 && x < kSquares && y < kSquares ? currents[y][x] : Current{};
		};
		for (int sweep = 0; sweep < kSweeps; ++sweep) {
			for (int y = 0; y < kPoints; ++y) {
				for (int x = 0; x < kPoints; ++x) {
					if (known[y][x])
						continue;
					const auto southWest = squareAt(x - 1, y - 1);
					const auto southEast = squareAt(x, y - 1);
					const auto northWest = squareAt(x - 1, y);
					const auto northEast = squareAt(x, y);
					float      wanted = 0.0f, total = 0.0f;
					const auto from = [&](int column, int row, const Current& a, const Current& b, float Current::*slope, float sign) {
						const float sum = a.weight + b.weight;
						if (sum <= 0.0f)
							return;
						wanted += sum * heights[row][column] + sign * (a.*slope * a.weight + b.*slope * b.weight);
						total += sum;
					};
					from(x - 1, y, southWest, northWest, &Current::east, 1.0f);
					from(x + 1, y, southEast, northEast, &Current::east, -1.0f);
					from(x, y - 1, southWest, southEast, &Current::north, 1.0f);
					from(x, y + 1, northWest, northEast, &Current::north, -1.0f);
					heights[y][x] += kOverRelaxation * (wanted / total - heights[y][x]);
				}
			}
		}
		return heights;
	}

	void RiverCurrents::Learn(WorldCell cell, std::span<const std::uint8_t, kPictureBytes> picture)
	{
		auto  currents = Read(picture);
		Lanes lanes;
		lanes.downstream = Climb(cell, currents, &Lanes::downstream);
		for (auto& row : currents) {
			for (auto& square : row)
				square = { -square.north, square.east, square.weight };
		}
		lanes.across = Climb(cell, currents, &Lanes::across);
		cells_.insert_or_assign(cell, lanes);
	}

	float RiverCurrents::Sample(const Heights& heights, float x, float y)
	{
		const float column = std::clamp(x, 0.0f, static_cast<float>(kSquares));
		const float row = std::clamp(y, 0.0f, static_cast<float>(kSquares));
		const int   left = std::min(static_cast<int>(column), kSquares - 1);
		const int   low = std::min(static_cast<int>(row), kSquares - 1);
		const float right = column - static_cast<float>(left);
		const float high = row - static_cast<float>(low);
		return std::lerp(std::lerp(heights[low][left], heights[low][left + 1], right),
			std::lerp(heights[low + 1][left], heights[low + 1][left + 1], right), high);
	}

	void RiverCurrents::LayWaves(WorldCell cell, std::span<SceneVertex> vertices, const GameTransform& world) const
	{
		constexpr float kSquareSize = kCellSize / static_cast<float>(kSquares);

		const auto found = cells_.find(cell);
		if (found == cells_.end())
			return;
		for (auto& vertex : vertices) {
			const Vec3  place = world.Apply({ vertex.position[0], vertex.position[1], vertex.position[2] });
			const float x = (place.x - static_cast<float>(cell.x) * kCellSize) / kSquareSize;
			const float y = (place.y - static_cast<float>(cell.y) * kCellSize) / kSquareSize;
			vertex.texcoord[0] = Sample(found->second.downstream, x, y) * kSquareSize / kWaveTile;
			vertex.texcoord[1] = Sample(found->second.across, x, y) * kSquareSize / kWaveTile;
		}
	}
}
