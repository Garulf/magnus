#pragma once

#include "core/distant_land.h"
#include "core/geometry.h"

#include "game_headers.h"

#include <d3d11.h>

#include <cmath>
#include <cstdlib>

namespace magnus::game
{
	inline Vec3 ToVec3(const RE::NiPoint3& p) { return { p.x, p.y, p.z }; }
	inline Vec3 ToVec3(const RE::NiColor& c) { return { c.red, c.green, c.blue }; }

	inline GameTransform ToGameTransform(const RE::NiTransform& transform)
	{
		GameTransform out;
		for (int r = 0; r < 3; ++r) {
			for (int c = 0; c < 3; ++c)
				out.rotation[r][c] = transform.rotate.entry[r][c];
		}
		out.translation = ToVec3(transform.translate);
		out.scale = transform.scale;
		return out;
	}

	// CommonLib declares D3D11 types of its own; these are the same COM objects.
	inline ID3D11Texture2D* TextureOf(const RE::NiSourceTexture* texture)
	{
		return texture && texture->rendererTexture ? reinterpret_cast<ID3D11Texture2D*>(texture->rendererTexture->texture) : nullptr;
	}

	inline ID3D11ShaderResourceView* ViewOf(const RE::NiSourceTexture* texture)
	{
		return texture && texture->rendererTexture ? reinterpret_cast<ID3D11ShaderResourceView*>(texture->rendererTexture->resourceView) : nullptr;
	}

	inline const char* NameOf(const RE::NiSourceTexture* texture)
	{
		const char* name = texture ? texture->name.c_str() : nullptr;
		return name ? name : "";
	}

	inline bool IsHidden(const RE::NiAVObject& object)
	{
		return object.GetFlags().any(RE::NiAVObject::Flag::kHidden);
	}

	// The cells around the player that are loaded in full.
	inline DetailedLand LoadedLand(Vec3 eye)
	{
		constexpr std::uint32_t kUsualGrid = 5;
		constexpr std::uint32_t kLargestGrid = 25;
		constexpr int           kFarthestLag = 2;

		const int   eyeX = static_cast<int>(std::floor(eye.x / kCellSize));
		const int   eyeY = static_cast<int>(std::floor(eye.y / kCellSize));
		const auto* world = RE::TES::GetSingleton();
		const auto  grid = world && world->gridCells ? world->gridCells->length : 0;
		const int   across = static_cast<int>(grid % 2 == 1 && grid <= kLargestGrid ? grid : kUsualGrid);
		const bool  believable = world && std::abs(world->currentGridX - eyeX) <= kFarthestLag && std::abs(world->currentGridY - eyeY) <= kFarthestLag;
		return believable ? DetailedLand::Around(world->currentGridX, world->currentGridY, across) : DetailedLand::Around(eyeX, eyeY, across);
	}

	inline RE::ShadowSceneNode* WorldScene()
	{
		return RE::BSShaderManager::State::GetSingleton().shadowSceneNode[0];
	}
}
