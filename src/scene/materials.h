#pragma once

#include "core/cover.h"
#include "core/settings.h"
#include "remix/runtime.h"
#include "scene/effects.h"
#include "scene/texture_bake.h"

#include "game_headers.h"

#include <RE/B/BSWaterShaderMaterial.h>

#include <deque>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace magnus
{
	struct ParticlePicture
	{
		TextureRef texture;
		// How many lines of a palette the texture holds on top of each other.
		std::uint32_t bands{ 0 };
		// Whether those lines are for opacity instead of colour.
		bool bandsByOpacity{ false };
	};

	// A second material that the game draws over a shape's own where it faces up, such as the moss of the forest.
	struct LaidOn
	{
		const RE::BSLightingShaderMaterialBase* material;
		GameCover                               numbers;
		float                                   picturesPerUnit;
	};
	std::optional<LaidOn> LaidOnOf(const RE::BSGeometry& shape);

	// The game's lamp hangs inside a torch, so the torch turns its back on it and stays dark. The traced lamp is a ball
	// that reaches out of the torch.
	inline constexpr float kLitByOwnLamp = 0.06f;

	// The surface that a material is for, in the space of its model.
	struct BareSurface
	{
		std::span<const SceneVertex>   vertices;
		std::span<const std::uint32_t> indices;
	};

	// Turns the game's lighting materials into Remix ones, sharing textures and equal materials.
	class MaterialLibrary
	{
	public:
		MaterialLibrary(Runtime& runtime, const Settings& settings);

		MaterialRef For(const RE::BSLightingShaderProperty& property, const RE::BSLightingShaderMaterialBase& material, const std::optional<LaidOn>& laidOn, float litShare,
			const BareSurface& surface);
		MaterialRef ForTerrain(const RE::BSLightingShaderMaterialLandscape& material, const BlendedLayers& layers);

		MaterialRef ForWater(const RE::BSWaterShaderMaterial& material, float current);

		// The red of the vertex colours picks the line of the palette.
		MaterialRef ForEffect(const EffectSource& effect, float vertexRed, float opacityLine);

		// Glowing spots, solid where the effect's picture is bright and see-through elsewhere.
		MaterialRef ForEmbers(const EffectSource& effect);

		MaterialRef ForCopies(const RE::NiSourceTexture* picture);

		ParticlePicture ForParticles(const EffectSource& effect, float particleRed);

		// Trees under snow, whose white needles light themselves up in the game. False until their picture is loaded.
		bool IsSnowyTree(const RE::BSLightingShaderProperty& property);

		// Once a frame. Repeats what was painted from the game's textures, which may not have been filled the first time.
		void PaintAgain();
		void ForgetUnused();

	private:
		using Sources = std::vector<RE::NiPointer<RE::NiSourceTexture>>;
		using Painter = std::function<TextureBaker::Picture()>;

		struct Fresh
		{
			std::weak_ptr<Texture> texture;
			TextureUse             use;
			std::uint32_t          maxSize;
			std::uint64_t          paintedAt;
			Sources                sources;
			Painter                paint;
		};

		struct Branches
		{
			RE::NiPointer<RE::NiSourceTexture> picture;
			std::uint64_t                      firstSeen{ 0 };
			std::optional<float>               gain{};
		};

		void        ReportPainting(ID3D11Texture2D& painted, const Fresh& fresh);
		TextureRef  Import(const RE::NiSourceTexture* texture, TextureUse use);
		// The sources live as long as the texture, so that their addresses in its key name nothing else meanwhile.
		// The game may give a picture a new view at any time, so painters ask for it each time.
		TextureRef  ImportPainted(std::uint64_t key, TextureUse use, std::uint32_t maxSize, Sources sources, Painter paint);
		Covering    ImportGround(const RE::BSLightingShaderMaterialLandscape& material, std::size_t layer);
		TextureRef  ImportSkin(const RE::BSLightingShaderMaterialBase& material);
		TextureRef  ImportRelief(const RE::NiSourceTexture* directions, const BareSurface& surface);
		void        ApplyGloss(MaterialDescription& description, const RE::BSLightingShaderProperty& property, const RE::BSLightingShaderMaterialBase& material);
		void        ApplyMirror(MaterialDescription& description, const RE::BSLightingShaderProperty& property, const RE::BSLightingShaderMaterialBase& material);
		TextureRef  ImportMirroring(const RE::NiSourceTexture* metal, const RE::NiSourceTexture* room, const RE::NiSourceTexture* mask, std::uint32_t channel, float strength);
		TextureRef  ImportValues(const RE::NiSourceTexture* picture, const TextureBaker::Ramp& ramp);
		TextureRef  ImportSpots(const RE::NiSourceTexture* picture);
		TextureRef  ImportSnowyBranches(const RE::NiSourceTexture* picture);
		TextureRef  ImportChanged(const RE::NiSourceTexture* picture, std::string_view change, const TextureBaker::Lookup& lookup);
		TextureRef  ImportThroughPalette(const EffectSource& effect, const TextureBaker::Lookup& lookup);
		SettledCover ImportSettled(const RE::BSLightingShaderProperty& property);
		SettledCover ImportSettled(const LaidOn& laidOn);
		MaterialRef  Share(MaterialDescription description);

		Runtime&                                                   runtime_;
		const Settings&                                            settings_;
		TextureBaker                                               baker_;
		std::unordered_map<std::uint64_t, std::weak_ptr<Texture>>  textures_;
		std::unordered_map<std::uint64_t, std::weak_ptr<Material>> materials_;
		std::unordered_map<std::uint64_t, Sources>                 sources_;
		std::deque<Fresh>                                          fresh_;
		std::unordered_map<const RE::NiSourceTexture*, Branches>   branches_;
		std::uint64_t                                              frame_{ 0 };
	};

	bool IsTerrain(const RE::BSShaderMaterial& material);

	// Moss or snow lies on it.
	bool IsCovered(const RE::BSLightingShaderProperty& property);

	// Changes with the light of windows, which follows the weather and the hour, and of torches, which the game fades in.
	std::uint64_t GlowHash(const RE::BSLightingShaderProperty& property);

	// Faces and bodies, whose textures are pale until the game colours them.
	bool IsSkin(const RE::BSShaderMaterial& material);
	// Changes with everything that colours the skin besides its own texture.
	std::uint64_t SkinToneHash(const RE::BSLightingShaderMaterialBase& material);
}
