#pragma once

#include "core/settings.h"
#include "remix/runtime.h"
#include "scene/effects.h"
#include "scene/texture_bake.h"

#include "game_headers.h"

#include <RE/B/BSWaterShaderMaterial.h>

#include <unordered_map>

namespace magnus
{
	struct ParticlePicture
	{
		TextureRef texture;
		// How many lines of a palette the texture holds on top of each other.
		std::uint32_t bands{ 0 };
	};

	// Turns the game's lighting materials into Remix ones, sharing textures and equal materials.
	class MaterialLibrary
	{
	public:
		MaterialLibrary(Runtime& runtime, const Settings& settings);

		MaterialRef For(const RE::BSLightingShaderProperty& property, const RE::BSLightingShaderMaterialBase& material);
		MaterialRef ForTerrain(const RE::BSLightingShaderMaterialLandscape& material, const BlendedLayers& layers);

		MaterialRef ForWater(const RE::BSWaterShaderMaterial& material);

		// The red of the vertex colours picks the line of the palette.
		MaterialRef ForEffect(const EffectSource& effect, float vertexRed);

		MaterialRef ForCopies(const RE::NiSourceTexture* picture);

		ParticlePicture ForParticles(const EffectSource& effect);

		void ForgetUnused();

	private:
		TextureRef  Import(const RE::NiSourceTexture* texture, TextureUse use);
		Covering    ImportGround(const RE::BSLightingShaderMaterialLandscape& material, std::size_t layer);
		TextureRef  ImportSkin(const RE::BSLightingShaderMaterialBase& material);
		// Null for a surface that is equally dull all over.
		TextureRef  ImportRoughness(const RE::BSLightingShaderProperty& property, const RE::BSLightingShaderMaterialBase& material);
		TextureRef  ImportThroughPalette(const EffectSource& effect, float row, std::uint32_t bands);
		MaterialRef Share(MaterialDescription description);

		Runtime&                                                   runtime_;
		const Settings&                                            settings_;
		TextureBaker                                               baker_;
		std::unordered_map<std::uint64_t, std::weak_ptr<Texture>>  textures_;
		std::unordered_map<std::uint64_t, std::weak_ptr<Material>> materials_;
	};

	bool IsTerrain(const RE::BSShaderMaterial& material);

	// Faces and bodies, whose textures are pale until the game colours them.
	bool IsSkin(const RE::BSShaderMaterial& material);
	// Changes with everything that colours the skin besides its own texture.
	std::uint64_t SkinToneHash(const RE::BSLightingShaderMaterialBase& material);
}
