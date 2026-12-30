#include "scene/rivers.h"

#include "log.h"
#include "scene/game.h"

#include <cstring>
#include <format>
#include <string>
#include <vector>

namespace magnus
{
	namespace
	{
		constexpr std::size_t   kHeaderSize = 128;
		constexpr std::size_t   kHeightAt = 12;
		constexpr std::size_t   kBitsAt = 88;
		constexpr std::uint32_t kBits = 32;

		// A city inside its walls shows the rivers of the land around it.
		const RE::TESWorldSpace* WorldWithRivers()
		{
			const auto* player = RE::PlayerCharacter::GetSingleton();
			const auto* world = player ? player->GetWorldspace() : nullptr;
			while (world && world->parentWorld && world->parentUseFlags.any(RE::TESWorldSpace::ParentUseFlag::kUseWaterData))
				world = world->parentWorld;
			return world;
		}

		std::string PathOfPicture(const RE::TESWorldSpace& world, WorldCell cell)
		{
			const auto* file = world.GetFile(0);
			return file ? std::format("textures\\water\\{}\\flow.{}.{}.dds", file->GetFilename(), cell.x, cell.y) : std::string{};
		}

		std::uint32_t NumberAt(const std::vector<std::uint8_t>& file, std::size_t offset)
		{
			std::uint32_t number = 0;
			std::memcpy(&number, file.data() + offset, sizeof(number));
			return number;
		}

		bool IsPlainPicture(const std::vector<std::uint8_t>& file)
		{
			constexpr std::uint32_t kSize = RiverCurrents::kPictureSize;
			return std::memcmp(file.data(), "DDS ", 4) == 0 && NumberAt(file, kHeightAt) == kSize && NumberAt(file, kHeightAt + 4) == kSize &&
			       NumberAt(file, kBitsAt) == kBits;
		}
	}

	bool Rivers::Learn(WorldCell cell)
	{
		const auto path = PathOfPicture(*world_, cell);
		if (path.empty())
			return false;
		std::vector<std::uint8_t>    file(kHeaderSize + RiverCurrents::kPictureBytes);
		RE::BSResourceNiBinaryStream stream(path);
		if (!stream.good() || !stream.read(file.data(), static_cast<std::uint32_t>(file.size())) || !IsPlainPicture(file)) {
			log::debug("no current in '{}'", path);
			return false;
		}
		currents_.Learn(cell, std::span(file).subspan<kHeaderSize, RiverCurrents::kPictureBytes>());
		log::debug("current from '{}'", path);
		return true;
	}

	bool Rivers::LayWaves(const RE::BSTriShape& plane, std::span<SceneVertex> vertices)
	{
		const auto* world = WorldWithRivers();
		if (world != world_) {
			currents_.Forget();
			still_.clear();
			world_ = world;
		}
		if (!world_)
			return false;
		const auto cell = CellAt(game::ToVec3(plane.worldBound.center));
		if (still_.contains(cell))
			return false;
		if (!currents_.Knows(cell) && !Learn(cell)) {
			still_.insert(cell);
			return false;
		}
		currents_.LayWaves(cell, vertices, game::ToGameTransform(plane.world));
		return true;
	}
}
