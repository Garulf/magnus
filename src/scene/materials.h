#pragma once

#include "core/settings.h"
#include "remix/runtime.h"

#include "game_headers.h"

#include <RE/B/BSWaterShaderMaterial.h>

#include <unordered_map>

namespace magnus
{
	// Turns the game's lighting materials into Remix ones, sharing textures and equal materials.
	class MaterialLibrary
	{
	public:
		MaterialLibrary(Runtime& runtime, const Settings& settings);

		MaterialRef For(const RE::BSLightingShaderProperty& property, const RE::BSLightingShaderMaterialBase& material);
		MaterialRef ForTerrainLayer(const RE::BSLightingShaderMaterialLandscape& material, std::size_t layer);

		MaterialRef ForWater(const RE::BSWaterShaderMaterial& material);

		void ForgetUnused();

	private:
		TextureRef  Import(const RE::NiSourceTexture* texture, TextureUse use);
		MaterialRef Share(MaterialDescription description);

		Runtime&                                                   runtime_;
		const Settings&                                            settings_;
		std::unordered_map<std::uint64_t, std::weak_ptr<Texture>>  textures_;
		std::unordered_map<std::uint64_t, std::weak_ptr<Material>> materials_;
	};

	bool IsTerrain(const RE::BSShaderMaterial& material);
}
